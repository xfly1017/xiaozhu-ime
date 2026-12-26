"""Test mixed-input span interpretation independently of product ranking/UI."""
import argparse
import ctypes as C
import hashlib
import json
import os
import time
import uuid
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BASE = ROOT/'build/mature-engine-baseline'
BUILD = BASE/'native-libime-1.1.14'
OUT = BASE/'mixed-review'


def main():
    global BUILD, OUT
    parser = argparse.ArgumentParser()
    parser.add_argument('--edit-graph', action='store_true')
    cli_options = parser.parse_args()
    if cli_options.edit_graph:
        BUILD = BASE/'native-edit-graph'
        OUT = BASE/'mixed-edit-review'
    OUT.mkdir(exist_ok=True)
    search = [os.add_dll_directory(str(p)) for p in [BUILD, BUILD/'bin', BASE/'windows-sdk/bin', BASE/'msys2/clang64/bin']]
    dll = C.CDLL(str(BUILD/'libmature_session_bridge.dll'))
    ptr, size, u64 = C.c_void_p, C.c_size_t, C.c_uint64
    signatures = {
        'create': ([C.c_char_p]*3, ptr), 'destroy': ([ptr], None),
        'clear': ([ptr], C.c_int), 'type': ([ptr, C.c_char_p], C.c_int),
        'load_english': ([ptr, C.c_char_p], C.c_int),
        'set_correction': ([ptr, C.c_int], C.c_int),
        'generation': ([ptr], u64), 'count': ([ptr], size),
        'text': ([ptr, C.c_int, size, ptr, size], size),
        'candidate_read': ([ptr, size, u64, C.POINTER(size), ptr, size], size),
        'select': ([ptr, size, u64], C.c_int), 'complete': ([ptr], C.c_int),
        'selected_length': ([ptr], size), 'backspace': ([ptr], C.c_int),
        'ack_commit': ([ptr, C.c_int], C.c_int), 'save': ([ptr, C.c_char_p], C.c_int),
        'mixed_count': ([ptr], size), 'mixed_truncated': ([ptr], C.c_int),
        'mixed_read': ([ptr, size, u64, C.POINTER(size), ptr, size], size),
        'mixed_span_count': ([ptr, size, u64], size),
        'mixed_span': ([ptr, size, size, u64, C.POINTER(size), C.POINTER(size), C.POINTER(C.c_int), ptr, size], size),
        'mixed_select': ([ptr, size, u64], C.c_int),
        'mixed_select_prefix': ([ptr, size, size, u64], C.c_int),
        'error': ([ptr, size], size),
    }
    for name, (args, result) in signatures.items():
        f = getattr(dll, 'fm_'+name);f.argtypes, f.restype = args, result

    def error():
        n = dll.fm_error(None, 0);b = C.create_string_buffer(n);dll.fm_error(b, n)
        return b.value.decode('utf-8')

    def ok(value):
        if not value:
            raise RuntimeError(error())
        return value

    def text(s, field):
        n = ok(dll.fm_text(s, field, 0, None, 0));b = C.create_string_buffer(n)
        ok(dll.fm_text(s, field, 0, b, n));return b.value.decode('utf-8')

    def pool(s, mixed):
        generation = dll.fm_generation(s)
        result = []
        count = dll.fm_mixed_count(s) if mixed else dll.fm_count(s)
        read = dll.fm_mixed_read if mixed else dll.fm_candidate_read
        for i in range(count):
            end = size();n = ok(read(s, i, generation, C.byref(end), None, 0))
            b = C.create_string_buffer(n);ok(read(s, i, generation, C.byref(end), b, n))
            row = dict(text=b.value.decode('utf-8'), end=end.value)
            if mixed:
                spans = []
                for j in range(dll.fm_mixed_span_count(s, i, generation)):
                    begin, finish, english = size(), size(), C.c_int()
                    args = (s, i, j, generation, C.byref(begin), C.byref(finish), C.byref(english))
                    n = ok(dll.fm_mixed_span(*args, None, 0));part = C.create_string_buffer(n)
                    ok(dll.fm_mixed_span(*args, part, n))
                    spans.append(dict(begin=begin.value, end=finish.value, english=bool(english.value), text=part.value.decode('utf-8')))
                row['spans'] = spans
            result.append(row)
        return result

    checks, rows = [], []

    def check(name, condition, evidence=None):
        checks.append(dict(name=name, passed=bool(condition), evidence=evidence))
        print(name, bool(condition), flush=True)

    assets = [str(BASE/'native-data/sc.dict').encode(), str(BASE/'native-data/zh_CN.lm').encode()]
    session = ok(dll.fm_create(*assets, None))
    try:
        if cli_options.edit_graph:
            ok(dll.fm_set_correction(session, 2))
        check('disabled-by-default', dll.fm_mixed_count(session) == 0)
        g = dll.fm_generation(session)
        check('bad-dictionary-preserves-session', not dll.fm_load_english(session, b'nonexistent-file') and dll.fm_generation(session) == g)
        ok(dll.fm_load_english(session, str(BASE/'native-data/en_dict.txt').encode()))
        cases = [
            ('appshang', 'app上'), ('appzhong', 'app中'), ('apphenhaoyong', 'app很好用'),
            ('zaiappshang', '在app上'), ('zhegeapphenhaoyong', '这个app很好用'),
            ('pythonjiaocheng', 'python教程'), ('androidbanben', 'android版本'),
            ('windowsxitong', 'windows系统'), ('chromeliulanqi', 'chrome浏览器'),
            ('woyongpythonxiedaima', '我用python写代码'), ('daochuweiexcel', '导出为excel'),
            ('woyongappxuepython', '我用app学python'), ('apphepython', 'app和python'),
            ('zhegecodeyoucuo', '这个code有错'), ('PYTHONjiaocheng', 'PYTHON教程'),
            ('MACHINEjiaocheng', 'MACHINE教程'), ('AIzhushou', 'AI助手'),
        ]
        for raw, expected in cases:
            ok(dll.fm_clear(session));ok(dll.fm_type(session, raw.encode()))
            original = pool(session, False)
            started = time.perf_counter();candidates = pool(session, True)
            elapsed = (time.perf_counter()-started)*1000
            hits = [i for i, c in enumerate(candidates) if c['text'] == expected and c['end'] == len(raw)]
            row = dict(raw=raw, expected=expected, found=bool(hits), ms=elapsed,
                       truncated=bool(dll.fm_mixed_truncated(session)), candidates=candidates)
            rows.append(row)
            check('coverage-'+raw, bool(hits), candidates[:5])
            check('query-preserves-native-'+raw, pool(session, False) == original and text(session, 0) == raw)
            if hits:
                i = hits[0];candidate = candidates[i];spans = candidate['spans']
                check('span-cover-'+raw, spans[0]['begin'] == 0 and spans[-1]['end'] == len(raw)
                      and all(a['end'] == b['begin'] for a, b in zip(spans, spans[1:]))
                      and ''.join(p['text'] for p in spans) == expected
                      and all(p['text'] == raw[p['begin']:p['end']] for p in spans if p['english']))
                g = dll.fm_generation(session)
                check('select-and-undo-'+raw, dll.fm_mixed_select(session, i, g)
                      and dll.fm_complete(session) and dll.fm_selected_length(session) == len(raw)
                      and text(session, 2) == expected and dll.fm_backspace(session)
                      and dll.fm_selected_length(session) == 0 and text(session, 0) == raw)
                check('reject-stale-mixed-'+raw, not dll.fm_mixed_select(session, i, g))
        ok(dll.fm_clear(session));ok(dll.fm_type(session, b'zaiappshang'))
        native = pool(session, False)
        prefix_matches = [i for i, c in enumerate(native) if c['text'] == '在' and c['end'] == 3]
        check('native-prefix-consumption-preserved', bool(prefix_matches), [c for c in native if c['text'] == '在'])
        if prefix_matches:
            i = prefix_matches[0]
            ok(dll.fm_select(session, i, dll.fm_generation(session)))
            tail = pool(session, True);i = next(i for i, c in enumerate(tail) if c['text'] == 'app上')
            check('prefix-relative-spans-absolute', tail[i]['spans'][0]['begin'] == 3 and tail[i]['end'] == 11)
            ok(dll.fm_mixed_select(session, i, dll.fm_generation(session)))
            check('two-stage-undo', text(session, 2) == '在app上' and dll.fm_backspace(session)
                  and dll.fm_selected_length(session) == 3 and text(session, 2) == '在'
                  and dll.fm_backspace(session) and dll.fm_selected_length(session) == 0)
        seeds = json.loads((ROOT/'data/mature_quality_seeds_v1.json').read_text(encoding='utf-8'))
        clean = []
        for seed in seeds:
            raw = seed['pinyin'].replace(' ', '')
            ok(dll.fm_clear(session));ok(dll.fm_type(session, raw.encode()))
            before = pool(session, False);other = pool(session, True)
            clean.append(dict(raw=raw, mixed_count=len(other), truncated=bool(dll.fm_mixed_truncated(session))))
            if before != pool(session, False):
                raise AssertionError('native pool changed on mixed query')
        check('native-clean-pools-unchanged', len(clean) == 24)
        check('clean-pinyin-not-split-into-English', all(not c['mixed_count'] for c in clean), clean)
        for raw in ['youshisha', 'app', 'qzxvshang', 'machinejiaocheng']:
            ok(dll.fm_clear(session));ok(dll.fm_type(session, raw.encode()))
            candidates = pool(session, True)
            check('no-implicit-raw-'+raw, not candidates, candidates[:5])
        if not cli_options.edit_graph:
            ok(dll.fm_clear(session));stress = 'appzai'*10;ok(dll.fm_type(session, stress.encode()))
            count = dll.fm_mixed_count(session)
            check('search-budget-exhaustion-visible', dll.fm_mixed_truncated(session) and text(session, 0) == stress,
                  dict(input=stress, count=count))
        ok(dll.fm_clear(session));ok(dll.fm_type(session, b'appshang'))
        options = pool(session, True);i = next(i for i, c in enumerate(options) if c['text'] == 'app上')
        g = dll.fm_generation(session)
        check('reject-invalid-prefix-range', not dll.fm_mixed_select_prefix(session, i, 0, g)
              and not dll.fm_mixed_select_prefix(session, i, 99, g) and dll.fm_generation(session) == g)
        ok(dll.fm_mixed_select_prefix(session, i, 1, g))
        check('select-English-prefix', dll.fm_selected_length(session) == 3 and text(session, 2) == 'app' and not dll.fm_complete(session))
        stale_end = size(999);stale_text = C.create_string_buffer(b'untouched')
        check('stale-mixed-read-preserves-output', not dll.fm_mixed_read(session, i, g, C.byref(stale_end), stale_text, len(stale_text))
              and stale_end.value == 999 and stale_text.value == b'untouched')
        remaining = pool(session, False)
        j = next(j for j, c in enumerate(remaining) if c['text'] == '上' and c['end'] == 8)
        ok(dll.fm_select(session, j, dll.fm_generation(session)))
        check('finish-prefix-with-native-Chinese', dll.fm_complete(session) and text(session, 2) == 'app上')
        check('English-prefix-paired-undo', dll.fm_backspace(session) and text(session, 2) == 'app'
              and dll.fm_selected_length(session) == 3 and dll.fm_backspace(session)
              and dll.fm_selected_length(session) == 0 and text(session, 0) == 'appshang')
        check('reject-load-during-composition', not dll.fm_load_english(session, str(BASE/'native-data/en_dict.txt').encode()))
        source = pool(session, True);i = next(i for i, c in enumerate(source) if c['text'] == 'app上')
        storage = OUT/('learning-'+uuid.uuid4().hex)
        ok(dll.fm_save(session, str(storage).encode()))
        before = (storage/'learning.snapshot').read_bytes()
        ok(dll.fm_mixed_select(session, i, dll.fm_generation(session)));ok(dll.fm_ack_commit(session, 1))
        ok(dll.fm_save(session, str(storage).encode()))
        check('mixed-commit-does-not-pollute-pinyin-learning', before == (storage/'learning.snapshot').read_bytes())
        result = dict(checks=checks, rows=rows, clean=clean,
                      correction_profile=2 if cli_options.edit_graph else 0,
                      english_sha256=hashlib.sha256((BASE/'native-data/en_dict.txt').read_bytes()).hexdigest(),
                      scope='coverage and session contracts; independent uncalibrated candidate source, not product accuracy')
        (OUT/'results.json').write_text(json.dumps(result, ensure_ascii=False, indent=2), encoding='utf-8')
        print('CONTRACTS', sum(c['passed'] for c in checks), '/', len(checks), 'COVERAGE', sum(r['found'] for r in rows), '/', len(rows), flush=True)
        return any(not c['passed'] for c in checks)
    finally:
        dll.fm_destroy(session)


if __name__ == '__main__':
    raise SystemExit(main())
