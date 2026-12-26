"""Isolated full-pinyin and NineKey probes. One process loads one bridge."""
import ctypes as C
import hashlib
import json
import os
import statistics
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BASE = ROOT / 'build/mature-engine-baseline'
ALLOWED = [
    BASE / 'windows-sdk/bin',
    BASE / 'msys2/clang64/bin',
]


def sha(path):
    digest = hashlib.sha256()
    with path.open('rb') as handle:
        for chunk in iter(lambda: handle.read(1024 * 1024), b''):
            digest.update(chunk)
    return digest.hexdigest()


def loaded_modules():
    kernel = C.WinDLL('kernel32', use_last_error=True)
    psapi = C.WinDLL('psapi', use_last_error=True)
    process = kernel.GetCurrentProcess()
    modules = (C.c_void_p * 1024)()
    needed = C.c_ulong()
    psapi.EnumProcessModules.argtypes = [C.c_void_p, C.POINTER(C.c_void_p), C.c_ulong, C.POINTER(C.c_ulong)]
    psapi.EnumProcessModules.restype = C.c_int
    kernel.GetModuleFileNameW.argtypes = [C.c_void_p, C.c_wchar_p, C.c_ulong]
    if not psapi.EnumProcessModules(process, modules, C.sizeof(modules), C.byref(needed)):
        raise RuntimeError('EnumProcessModules failed')
    count = needed.value // C.sizeof(C.c_void_p)
    found = []
    for index in range(count):
        buffer = C.create_unicode_buffer(32768)
        if kernel.GetModuleFileNameW(modules[index], buffer, len(buffer)) and buffer.value:
            found.append(buffer.value)
    return found


def bind(dll):
    P, N, G = C.c_void_p, C.c_size_t, C.c_uint64
    names = {
        'create': ([C.c_char_p] * 3, P), 'destroy': ([P], None), 'clear': ([P], C.c_int),
        'type': ([P, C.c_char_p], C.c_int), 'set_correction': ([P, C.c_int], C.c_int),
        'count': ([P], N), 'generation': ([P], G), 'text': ([P, C.c_int, N, P, N], N),
        'candidate_end': ([P, N], N), 'select': ([P, N, G], C.c_int), 'backspace': ([P], C.c_int),
        'selected_length': ([P], N), 'error': ([P, N], N),
    }
    for name, (args, result) in names.items():
        fn = getattr(dll, 'fm_' + name)
        fn.argtypes, fn.restype = args, result
    optional = {}
    for name, args, result in (
        ('candidate_pinyin', [P, N, G, P, N], N),
        ('phonetic_options', [P, P, N], N),
        ('confirm_phonetic', [P, N, N, C.c_char_p, G], C.c_int)):
        try:
            fn = getattr(dll, 'fm_' + name)
        except AttributeError:
            continue
        fn.argtypes, fn.restype = args, result
        optional[name] = fn
    return optional


def text_of(dll, session, field, index=0):
    size = dll.fm_text(session, field, index, None, 0)
    if not size:
        return ''
    buffer = C.create_string_buffer(size)
    if not dll.fm_text(session, field, index, buffer, size):
        raise RuntimeError('text failed')
    return buffer.value.decode()


def rows_of(dll, session, optional):
    generation = dll.fm_generation(session)
    rows = []
    for index in range(dll.fm_count(session)):
        reading = ''
        if 'candidate_pinyin' in optional:
            size = optional['candidate_pinyin'](session, index, generation, None, 0)
            if size:
                buffer = C.create_string_buffer(size)
                if optional['candidate_pinyin'](session, index, generation, buffer, size):
                    reading = buffer.value.decode()
        rows.append({'word': text_of(dll, session, 3, index), 'end': int(dll.fm_candidate_end(session, index)), 'reading': reading})
    return rows


def query(dll, session, raw, profile):
    if not dll.fm_clear(session) or not dll.fm_set_correction(session, profile) or not dll.fm_type(session, raw.encode()):
        raise RuntimeError('query failed for profile %s' % profile)
    return rows_of(dll, session, bind(dll))


def median_after_warmup(dll, session, raw, profile):
    for _ in range(2):
        query(dll, session, raw, profile)
    samples = []
    for _ in range(5):
        started = time.perf_counter()
        query(dll, session, raw, profile)
        samples.append((time.perf_counter() - started) * 1000)
    return {'warmupExcluded': 2, 'samplesMs': [round(item, 1) for item in samples], 'medianMs': round(statistics.median(samples), 1)}


def identity(build, modules):
    build = build.resolve()
    expected = {
        'bridge': build / 'libmature_session_bridge.dll',
        'core': build / 'bin' / 'libIMECore.dll',
        'pinyin': build / 'bin' / 'libIMEPinyin.dll',
    }
    found = {}
    for key, path in expected.items():
        matches = [item for item in modules if Path(item).resolve() == path.resolve()]
        if len(matches) != 1:
            raise RuntimeError('loaded module mismatch for ' + key)
        found[key] = {'path': str(path), 'sha256': sha(path)}
    allowed_roots = [build.resolve(), *[item.resolve() for item in ALLOWED]]
    extra = []
    for item in modules:
        resolved = Path(item).resolve()
        name = resolved.name.lower()
        if name in {'libimecore.dll', 'libimepinyin.dll', 'libmature_session_bridge.dll'}:
            continue
        if any(resolved == root or root in resolved.parents for root in allowed_roots):
            extra.append(str(resolved))
    return {'modules': found, 'allowedSharedDependencies': extra, 'allowedRoots': [str(item) for item in allowed_roots]}


def worker(build, mode):
    build = Path(build).resolve()
    os.environ['PATH'] = ';'.join(str(item) for item in [build, build / 'bin', *ALLOWED])
    for item in [build, build / 'bin', *ALLOWED]:
        os.add_dll_directory(str(item))
    dll = C.CDLL(str(build / 'libmature_session_bridge.dll'))
    optional = bind(dll)
    session = dll.fm_create(str(BASE / 'native-data/sc.dict').encode(), str(BASE / 'native-data/zh_CN.lm').encode(), None)
    if not session:
        raise RuntimeError('create failed')
    checks = {}
    profile = 3 if mode == 'nine' else 2
    if mode == 'nine' and not dll.fm_set_correction(session, 3):
        raise RuntimeError('ninekey profile 3 is not supported by this bridge')
    raw = '94694664' if mode == 'nine' else 'yinzhong'
    rows = query(dll, session, raw, profile)
    initial = list(rows)
    checks['mode-honored'] = profile == (3 if mode == 'nine' else 2)
    yin = next((item for item in rows if item['word'] == '殷'), None)
    checks['yin-present'] = yin is not None
    if mode == 'nine':
        checks['yin-reading-is-yin'] = bool(yin and yin['reading'].split("'")[0] == 'yin')
        checks['yin-consumes-three-digits'] = bool(yin and yin['end'] == 3)
    else:
        checks['full-has-both-prefix-lengths'] = any(item['end'] < 3 for item in rows) and any(item['end'] >= 3 for item in rows)
        checks['yin-consumes-yin'] = bool(yin and yin['end'] == 3)
    if yin:
        index = rows.index(yin)
        generation = dll.fm_generation(session)
        checks['select-yin'] = bool(dll.fm_select(session, index, generation) and dll.fm_selected_length(session) == yin['end'] and text_of(dll, session, 2) == '殷')
        checks['tail-remains'] = text_of(dll, session, 0) == raw
        if mode == 'nine' and 'phonetic_options' in optional and 'confirm_phonetic' in optional:
            dll.fm_backspace(session)
            query(dll, session, raw, profile)
            size = optional['phonetic_options'](session, None, 0)
            buffer = C.create_string_buffer(size)
            optional['phonetic_options'](session, buffer, size)
            line = next((item for item in buffer.value.decode().splitlines() if item.endswith('\tyin')), None)
            checks['yin-syllable-offered'] = line is not None
            if line:
                generation, begin, end, spelling = line.split('\t')
                checks['confirm-yin-syllable'] = bool(optional['confirm_phonetic'](session, int(begin), int(end), spelling.encode(), int(generation)))
                checks['undo-syllable'] = bool(dll.fm_backspace(session) and text_of(dll, session, 0) == raw and dll.fm_selected_length(session) == 0)
                query(dll, session, raw, profile)
                size = optional['phonetic_options'](session, None, 0)
                buffer = C.create_string_buffer(size)
                optional['phonetic_options'](session, buffer, size)
                line = next(item for item in buffer.value.decode().splitlines() if item.endswith('\tyin'))
                generation, begin, end, spelling = line.split('\t')
                checks['reconfirm-yin-syllable'] = bool(optional['confirm_phonetic'](session, int(begin), int(end), spelling.encode(), int(generation)))
                dll.fm_backspace(session)
                rows = query(dll, session, raw, profile)
                yin = next(item for item in rows if item['word'] == '殷' and item['end'] == 3)
                index = rows.index(yin)
                dll.fm_select(session, index, dll.fm_generation(session))
        follow = rows_of(dll, session, optional)
        chong = next((item for item in follow if item['word'] == '重'), None)
        checks['chong-offered-after-yin'] = chong is not None
        if chong:
            checks['select-chong-makes-phrase'] = bool(dll.fm_select(session, follow.index(chong), dll.fm_generation(session)) and text_of(dll, session, 2) == '殷重')
            checks['undo-chong-keeps-yin'] = bool(dll.fm_backspace(session) and text_of(dll, session, 2) == '殷')
            checks['undo-yin-restores-raw'] = bool(dll.fm_backspace(session) and dll.fm_selected_length(session) == 0 and text_of(dll, session, 0) == raw)
            rows = query(dll, session, raw, profile)
            checks['reselectable-after-undo'] = any(item['word'] == '殷' for item in rows)
    timing = median_after_warmup(dll, session, raw, profile)
    dll.fm_destroy(session)
    report = {
        'mode': mode,
        'input': raw,
        'profile': profile,
        'identity': identity(build, loaded_modules()),
        'checks': checks,
        'timing': timing,
        'candidates': initial,
        'scope': 'probe only; timing median is not an optimization verdict',
    }
    return report


def main():
    if len(sys.argv) > 1 and sys.argv[1] == '--worker':
        report = worker(sys.argv[2], sys.argv[3])
        Path(sys.argv[4]).write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')
        failed = [key for key, value in report['checks'].items() if not value]
        print(json.dumps({'mode': report['mode'], 'failed': failed, 'candidates': len(report['candidates']), 'medianMs': report['timing']['medianMs']}, ensure_ascii=True))
        raise SystemExit(1 if failed else 0)
    if len(sys.argv) < 4:
        raise SystemExit('usage: test_isolated_mature_behavior.py <current-build> <fixed-build> <report-dir>')
    current, fixed, out = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve(), Path(sys.argv[3]).resolve()
    out.mkdir(parents=True, exist_ok=True)
    results = {}
    for label, build in (('current', current), ('fixed', fixed)):
        for mode in ('full', 'nine'):
            target = out / ('%s-%s.json' % (label, mode))
            env = os.environ.copy()
            env['PATH'] = ';'.join(str(item) for item in [build, build / 'bin', *ALLOWED])
            run = subprocess.run([sys.executable, '-X', 'utf8', str(Path(__file__).resolve()), '--worker', str(build), mode, str(target)], env=env)
            results['%s-%s' % (label, mode)] = run.returncode
    def load(name):
        return json.loads((out / name).read_text(encoding='utf-8'))
    comparison = {}
    for mode in ('full', 'nine'):
        left, right = load('current-%s.json' % mode), load('fixed-%s.json' % mode)
        comparison[mode] = {
            'candidateCount': [len(left['candidates']), len(right['candidates'])],
            'sameWordsOrderEndsReadings': left['candidates'] == right['candidates'],
            'medianMs': [left['timing']['medianMs'], right['timing']['medianMs']],
        }
    summary = {'processes': results, 'comparison': comparison, 'note': 'Full and NineKey are separate. Equal candidates do not prove the segmentgraph change is absent; this input may not exercise it.'}
    (out / 'comparison.json').write_text(json.dumps(summary, ensure_ascii=False, indent=2), encoding='utf-8')
    print(json.dumps(summary, ensure_ascii=True, indent=2))
    stable = current != fixed or all(item['sameWordsOrderEndsReadings'] for item in comparison.values())
    raise SystemExit(0 if stable and all(code == 0 for code in results.values()) else 1)


if __name__ == '__main__':
    main()
