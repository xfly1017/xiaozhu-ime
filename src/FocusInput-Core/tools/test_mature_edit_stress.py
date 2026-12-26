"""Bound the known long-input failure in an isolated child process."""
import argparse
import ctypes as C
import json
import os
import subprocess
import sys
import time
from pathlib import Path

BASE = Path(__file__).resolve().parents[1]/'build/mature-engine-baseline'
BUILD = BASE/'native-edit-graph'


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--worker', action='store_true')
    parser.add_argument('--raw', default='appzai'*10)
    parser.add_argument('--matrix', action='store_true')
    parser.add_argument('--stage-timing', action='store_true')
    args = parser.parse_args()
    if not args.raw.isascii() or len(args.raw)>64 or any(c not in "abcdefghijklmnopqrstuvwxyz'" for c in args.raw):
        raise ValueError('stress input must fit the full-pinyin API')
    if args.worker:
        search = [os.add_dll_directory(str(p)) for p in [BUILD, BUILD/'bin', BASE/'windows-sdk/bin', BASE/'msys2/clang64/bin']]
        dll = C.CDLL(str(BUILD/'libmature_session_bridge.dll'))
        dll.fm_create.argtypes = [C.c_char_p]*3;dll.fm_create.restype = C.c_void_p
        dll.fm_set_correction.argtypes = [C.c_void_p, C.c_int]
        dll.fm_type.argtypes = [C.c_void_p, C.c_char_p]
        dll.fm_destroy.argtypes = [C.c_void_p]
        session = dll.fm_create(str(BASE/'native-data/sc.dict').encode(), str(BASE/'native-data/zh_CN.lm').encode(), None)
        if not session or not dll.fm_set_correction(session, 2):
            raise RuntimeError('engine setup failed')
        try:
            print('INPUT_START', flush=True)
            start = time.perf_counter()
            success = dll.fm_type(session, args.raw.encode('ascii'))
            print(json.dumps(dict(success=bool(success), query_ms=(time.perf_counter()-start)*1000)), flush=True)
            return not success
        finally:
            dll.fm_destroy(session)
    if args.matrix:
        cases = ['appzai'*10, 'a'*64, 'qzxv'*16, "ni'hao'"*8,
                 'womenmingtianzaishuo'*3, 'bijiaoqiang'*5]
        results = []
        for raw in cases:
            run = subprocess.run([sys.executable, '-X', 'utf8', str(Path(__file__).resolve()), '--raw', raw] + (['--stage-timing'] if args.stage_timing else []),
                                 capture_output=True, text=True, encoding='utf-8', timeout=10)
            result = json.loads(run.stdout.strip().splitlines()[-1])
            if not result['timed_out']:
                lines = result.get('output', '').strip().splitlines()
                if lines and lines[-1].startswith('{'):
                    result['query_ms'] = json.loads(lines[-1]).get('query_ms')
            results.append(result)
            print('MATRIX', len(raw), result['passed'], result.get('timed_out'), result.get('query_ms'), flush=True)
        out = BASE/'mixed-edit-review'
        (out/'stress-matrix.json').write_text(json.dumps(results, indent=2), encoding='utf-8')
        return any(not r['passed'] for r in results)
    command = [sys.executable, '-X', 'utf8', str(Path(__file__).resolve()), '--worker', '--raw', args.raw]
    try:
        env = dict(os.environ)
        if args.stage_timing:
            env['FOCUS_EDIT_STAGE_TIMING'] = '1'
        run = subprocess.run(command, capture_output=True, text=True, encoding='utf-8', timeout=5, env=env)
        result = dict(passed=run.returncode == 0, timed_out=False, output=run.stdout, error=run.stderr)
    except subprocess.TimeoutExpired as exc:
        output = exc.stdout or b''
        result = dict(passed=False, timed_out=True, output=output.decode('utf-8') if isinstance(output, bytes) else output)
    result.update(input=args.raw, timeout_seconds=5, scope='process boundary, not an engine cancellation mechanism')
    out = BASE/'mixed-edit-review';out.mkdir(exist_ok=True)
    (out/'stress.json').write_text(json.dumps(result, indent=2), encoding='utf-8')
    print(json.dumps(result), flush=True)
    return not result['passed']


if __name__ == '__main__':
    raise SystemExit(main())
