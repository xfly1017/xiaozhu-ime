"""Inspect isolated edit-graph regressions, selection ranges, and learning contracts."""
import ctypes as C
import json
import os
import sys
import uuid
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BASE = ROOT/'build/mature-engine-baseline'
BUILD = Path(sys.argv[1]) if len(sys.argv) > 1 else BASE/'native-edit-graph'
OUT = BASE/'edit-graph-contracts'


def main():
    OUT.mkdir(exist_ok=True)
    search = [os.add_dll_directory(str(p)) for p in [BUILD, BUILD/'bin', BASE/'windows-sdk/bin', BASE/'msys2/clang64/bin']]
    dll = C.CDLL(str(BUILD/'libmature_session_bridge.dll'))
    ptr, size, u64 = C.c_void_p, C.c_size_t, C.c_uint64
    signatures = {
        'create': ([C.c_char_p]*3, ptr), 'destroy': ([ptr], None),
        'clear': ([ptr], C.c_int), 'type': ([ptr, C.c_char_p], C.c_int),
        'set_correction': ([ptr, C.c_int], C.c_int), 'generation': ([ptr], u64),
        'count': ([ptr], size), 'candidate_read': ([ptr, size, u64, C.POINTER(size), ptr, size], size),
        'text': ([ptr, C.c_int, size, ptr, size], size),
        'select': ([ptr, size, u64], C.c_int), 'complete': ([ptr], C.c_int),
        'selected_length': ([ptr], size), 'backspace': ([ptr], C.c_int),
        'ack_commit': ([ptr, C.c_int], C.c_int), 'save': ([ptr, C.c_char_p], C.c_int),
    }
    for name, (args, result) in signatures.items():
        f = getattr(dll, 'fm_'+name);f.argtypes, f.restype = args, result
    assets = [str(BASE/'native-data/sc.dict').encode(), str(BASE/'native-data/zh_CN.lm').encode()]

    def new(user=None):
        s = dll.fm_create(*assets, str(user).encode('utf-8') if user else None)
        if not s:
            raise RuntimeError('native create failed')
        return s

    def text(s, field):
        n = dll.fm_text(s, field, 0, None, 0)
        if not n:
            raise RuntimeError('text query failed')
        b = C.create_string_buffer(n);dll.fm_text(s, field, 0, b, n)
        return b.value.decode('utf-8')

    def pool(s, limit=5):
        g = dll.fm_generation(s);result = []
        for i in range(min(limit, dll.fm_count(s))):
            end = size();n = dll.fm_candidate_read(s, i, g, C.byref(end), None, 0)
            if not n:
                raise RuntimeError('candidate query failed')
            b = C.create_string_buffer(n);dll.fm_candidate_read(s, i, g, C.byref(end), b, n)
            result.append(dict(text=b.value.decode('utf-8'), end=end.value))
        return result

    def query(s, raw, profile, limit=5):
        if not dll.fm_clear(s) or not dll.fm_set_correction(s, profile) or not dll.fm_type(s, raw.encode('ascii')):
            raise RuntimeError('input failed')
        return pool(s, limit)

    checks, diagnostics, ordinary = [], [], []

    def check(name, condition, evidence=None):
        checks.append(dict(name=name, passed=bool(condition), evidence=evidence))
        print(name, bool(condition), flush=True)

    s = new()
    try:
        cases = []
        for filename in ['model_eval_cases.json', 'model_eval_holdout.json']:
            cases.extend(c for c in json.loads((ROOT/'data'/filename).read_text(encoding='utf-8')) if not c['context'])
        for case in cases:
            raw = case['pinyin'].replace(' ', '')
            profiles = {str(p): query(s, raw, p) for p in [0, 1, 2]}
            hits = {p: dict(top1=bool(pool) and pool[0]['text'] in case['expected'] and pool[0]['end'] == len(raw),
                            top5=any(c['text'] in case['expected'] and c['end'] == len(raw) for c in pool))
                    for p, pool in profiles.items()}
            ordinary.append(dict(case=case, profiles=profiles, hits=hits))
        for raw in ['biijaoqiang', 'zhinengjiuzheng', 'buzhaojigaidaima', 'youshisha', 'you', 'ni', 'wo', 'ai', 'an']:
            diagnostics.append(dict(raw=raw, profiles={str(p): query(s, raw, p, 10) for p in [0, 1, 2]}))
        candidates = query(s, 'biijaoqiang', 2, 1000)
        full = next((i for i, c in enumerate(candidates) if c['text'] == '比较强' and c['end'] == 11), None)
        check('generic-swap-target-available', full is not None, candidates[:5])
        if full is not None:
            g = dll.fm_generation(s)
            check('corrected-full-consumption', dll.fm_select(s, full, g) and dll.fm_complete(s) and dll.fm_selected_length(s) == 11 and text(s, 2) == '比较强')
            check('corrected-undo-preserves-raw', dll.fm_backspace(s) and text(s, 0) == 'biijaoqiang' and dll.fm_selected_length(s) == 0)
            check('corrected-stale-selection-rejected', not dll.fm_select(s, full, g))
            prefixes = pool(s, 1000)
            prefix = next((i for i, c in enumerate(prefixes) if c['text'] == '比较' and c['end'] == 6), None)
            check('corrected-prefix-range', prefix is not None)
            if prefix is not None:
                check('corrected-prefix-select', dll.fm_select(s, prefix, dll.fm_generation(s)) and dll.fm_selected_length(s) == 6 and not dll.fm_complete(s))
                remaining = pool(s, 1000)
                last = next(i for i, c in enumerate(remaining) if c['text'] == '强' and c['end'] == 11)
                check('corrected-tail-absolute-range', dll.fm_select(s, last, dll.fm_generation(s)) and dll.fm_complete(s))
                check('corrected-two-step-undo', dll.fm_backspace(s) and dll.fm_selected_length(s) == 6
                      and dll.fm_backspace(s) and dll.fm_selected_length(s) == 0 and text(s, 0) == 'biijaoqiang')
            user = OUT/('学习-'+uuid.uuid4().hex)
            candidates = query(s, 'biijaoqiang', 2, 1000)
            i = next(i for i, c in enumerate(candidates) if c['text'] == '比较强' and c['end'] == 11)
            check('corrected-commit-and-save', dll.fm_select(s, i, dll.fm_generation(s)) and dll.fm_ack_commit(s, 1)
                  and dll.fm_save(s, str(user).encode('utf-8')))
            restored = new(user)
            try:
                restored_pool = query(restored, 'bijiaoqiang', 0)
                check('corrected-learning-uses-valid-pinyin', any(c['text'] == '比较强' and c['end'] == 11 for c in restored_pool), restored_pool)
            finally:
                dll.fm_destroy(restored)
        totals = {str(p): dict(top1=sum(r['hits'][str(p)]['top1'] for r in ordinary),
                               top5=sum(r['hits'][str(p)]['top5'] for r in ordinary), total=len(ordinary)) for p in [0, 1, 2]}
        regressions = {metric: [r for r in ordinary if r['hits']['1'][metric] and not r['hits']['2'][metric]] for metric in ['top1', 'top5']}
        check('ordinary-no-top1-or-top5-regressions', not any(regressions.values()),
              {metric: [r['case']['pinyin'] for r in values] for metric, values in regressions.items()})
        result = dict(checks=checks, ordinary=ordinary, totals=totals, regressions=regressions, diagnostics=diagnostics,
                      scope='reused development cases; quality regressions are reported, not hidden by contract exit status')
        (OUT/'results.json').write_text(json.dumps(result, ensure_ascii=False, indent=2), encoding='utf-8')
        print('ORDINARY', json.dumps(totals), 'REGRESSIONS', {k: len(v) for k, v in regressions.items()}, flush=True)
        print('CONTRACTS', sum(c['passed'] for c in checks), '/', len(checks), flush=True)
        return any(not c['passed'] for c in checks)
    finally:
        dll.fm_destroy(s)


if __name__ == '__main__':
    raise SystemExit(main())
