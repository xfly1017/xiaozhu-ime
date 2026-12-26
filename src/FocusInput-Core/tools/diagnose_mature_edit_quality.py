"""Contrast observed candidates under default and broad search; no ranking changes."""
import ctypes as C
import json
import os
import time
from pathlib import Path

BASE = Path(__file__).resolve().parents[1]/'build/mature-engine-baseline'
BUILD = BASE/'native-edit-graph'


def main():
    search = [os.add_dll_directory(str(p)) for p in [BUILD, BUILD/'bin', BASE/'windows-sdk/bin', BASE/'msys2/clang64/bin']]
    dll = C.CDLL(str(BUILD/'libmature_session_bridge.dll'))
    ptr, size, u64 = C.c_void_p, C.c_size_t, C.c_uint64
    signatures = {
        'create': ([C.c_char_p]*3, ptr), 'destroy': ([ptr], None),
        'type': ([ptr, C.c_char_p], C.c_int), 'set_correction': ([ptr, C.c_int], C.c_int),
        'generation': ([ptr], u64), 'count': ([ptr], size),
        'text': ([ptr, C.c_int, size, ptr, size], size),
        'candidate_end': ([ptr, size], size),
        'debug_search': ([ptr, size, size, size], C.c_int),
        'debug_candidate': ([ptr, size, u64, ptr, size], size),
    }
    for name, (args, result) in signatures.items():
        function = getattr(dll, 'fm_'+name);function.argtypes, function.restype = args, result
    cases = [('zhegefangfakeyishisih', '这个方法可以试试'), ('nikeyishuomnayidian', '你可以说慢一点')]
    rows = []
    for raw, target in cases:
        for profile, wide in [(1, False), (2, False), (2, True)]:
            session = dll.fm_create(str(BASE/'native-data/sc.dict').encode(), str(BASE/'native-data/zh_CN.lm').encode(), None)
            if not session or not dll.fm_set_correction(session, profile):
                raise RuntimeError('session setup failed')
            try:
                if wide and not dll.fm_debug_search(session, 64, 0, 0):
                    raise RuntimeError('search setup failed')
                start = time.perf_counter()
                if not dll.fm_type(session, raw.encode()):
                    raise RuntimeError('input failed')
                elapsed = (time.perf_counter()-start)*1000
                generation = dll.fm_generation(session);pool = []
                for i in range(dll.fm_count(session)):
                    n = dll.fm_text(session, 3, i, None, 0);text = C.create_string_buffer(n)
                    dll.fm_text(session, 3, i, text, n)
                    value = text.value.decode('utf-8')
                    end = dll.fm_candidate_end(session, i)
                    row = dict(index=i, text=value, end=end)
                    if i < 8 or value == target:
                        n = dll.fm_debug_candidate(session, i, generation, None, 0)
                        if not n:
                            raise RuntimeError('diagnostic query failed')
                        trace = C.create_string_buffer(n)
                        dll.fm_debug_candidate(session, i, generation, trace, n)
                        row['trace'] = trace.value.decode('utf-8')
                    pool.append(row)
                result = dict(raw=raw, target=target, profile=profile, wide=wide, ms=elapsed,
                              target_positions=[r['index'] for r in pool if r['text'] == target and r['end'] == len(raw)], candidates=pool)
                rows.append(result)
                print(raw, profile, wide, 'TARGET', result['target_positions'], 'MS', round(elapsed, 2), flush=True)
            finally:
                dll.fm_destroy(session)
    out = BASE/'edit-quality-diagnostics';out.mkdir(exist_ok=True)
    (out/'results.json').write_text(json.dumps(rows, ensure_ascii=False, indent=2), encoding='utf-8')


if __name__ == '__main__':
    main()
