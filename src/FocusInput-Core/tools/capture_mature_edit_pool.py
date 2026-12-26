"""Capture every candidate and range in a fresh process for equivalence review."""
import argparse
import ctypes as C
import hashlib
import json
import os
import statistics
import time
from pathlib import Path
from eval_mature_correction import cases

ROOT = Path(__file__).resolve().parents[1]
BASE = ROOT/'build/mature-engine-baseline'
BUILD = BASE/'native-edit-graph'


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('label', choices=['before-dedup', 'after-dedup', 'repeat-a', 'repeat-b', 'queue-before', 'queue-after'])
    args = parser.parse_args()
    search = [os.add_dll_directory(str(p)) for p in [BUILD, BUILD/'bin', BASE/'windows-sdk/bin', BASE/'msys2/clang64/bin']]
    dll = C.CDLL(str(BUILD/'libmature_session_bridge.dll'))
    ptr, size, u64 = C.c_void_p, C.c_size_t, C.c_uint64
    for name, arguments, result in [
        ('create', [C.c_char_p]*3, ptr), ('destroy', [ptr], None),
        ('clear', [ptr], C.c_int), ('type', [ptr, C.c_char_p], C.c_int),
        ('set_correction', [ptr, C.c_int], C.c_int), ('generation', [ptr], u64),
        ('count', [ptr], size), ('candidate_read', [ptr, size, u64, C.POINTER(size), ptr, size], size),
    ]:
        f = getattr(dll, 'fm_'+name);f.argtypes, f.restype = arguments, result
    s = dll.fm_create(str(BASE/'native-data/sc.dict').encode(), str(BASE/'native-data/zh_CN.lm').encode(), None)
    if not s or not dll.fm_set_correction(s, 2):
        raise RuntimeError('create/configuration failed')
    rows = []
    try:
        for number, case in enumerate(cases()):
            if not dll.fm_clear(s):
                raise RuntimeError('clear failed')
            start = time.perf_counter()
            if not dll.fm_type(s, case['raw'].encode()):
                raise RuntimeError('input failed')
            count = dll.fm_count(s)
            decode_ms = (time.perf_counter()-start)*1000
            generation = dll.fm_generation(s);pool = []
            for i in range(count):
                end = size();n = dll.fm_candidate_read(s, i, generation, C.byref(end), None, 0)
                if not n:
                    raise RuntimeError('candidate read failed')
                b = C.create_string_buffer(n)
                if dll.fm_candidate_read(s, i, generation, C.byref(end), b, n) != n:
                    raise RuntimeError('candidate changed')
                pool.append(dict(text=b.value.decode('utf-8'), end=end.value))
            rows.append(dict(raw=case['raw'], family=case['family'], pool=pool, decode_ms=decode_ms))
            if number % 50 == 0:
                print('CASE', number, flush=True)
    finally:
        dll.fm_destroy(s)
    out = BASE/'edit-state-review';out.mkdir(exist_ok=True)
    result = dict(rows=rows, p50_decode_ms=statistics.median(r['decode_ms'] for r in rows),
                  dll_sha256=hashlib.sha256((BUILD/'libmature_session_bridge.dll').read_bytes()).hexdigest(),
                  pinyin_sha256=hashlib.sha256((BUILD/'bin/libIMEPinyin.dll').read_bytes()).hexdigest())
    (out/(args.label+'.json')).write_text(json.dumps(result, ensure_ascii=False), encoding='utf-8')
    print('P50_DECODE_MS', result['p50_decode_ms'], flush=True)
    if args.label in ['after-dedup', 'repeat-b', 'queue-after']:
        reference = 'queue-before' if args.label == 'queue-after' else ('repeat-a' if args.label == 'repeat-b' else 'before-dedup')
        before = json.loads((out/(reference+'.json')).read_text(encoding='utf-8'))
        differences = [a['raw'] for a, b in zip(before['rows'], rows) if a['raw'] != b['raw'] or a['pool'] != b['pool']]
        top5 = [a['raw'] for a, b in zip(before['rows'], rows) if a['pool'][:5] != b['pool'][:5]]
        comparison = dict(differences=differences, top5_differences=top5,
                          before_p50=before['p50_decode_ms'], after_p50=result['p50_decode_ms'],
                          same_binaries=all(before.get(key)==result[key] for key in ['dll_sha256', 'pinyin_sha256']))
        name = 'queue-comparison.json' if args.label == 'queue-after' else ('repeat-comparison.json' if args.label == 'repeat-b' else 'comparison.json')
        (out/name).write_text(json.dumps(comparison, ensure_ascii=False, indent=2), encoding='utf-8')
        print('FULL_POOL_DIFFERENCES', len(differences), flush=True)
        return bool(differences)


if __name__ == '__main__':
    raise SystemExit(main())
