"""Run the isolated shared-kernel prototype. No private data or product installation."""
import argparse
import ctypes as C
import json
import os
from pathlib import Path
import tempfile
import time

BASE = Path(__file__).resolve().parents[1] / 'build/mature-engine-baseline'
OUT = BASE / 'ninekey-prototype'
KEYS = str.maketrans('abcdefghijklmnopqrstuvwxyz', '22233344455566677778889999')


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--input', default='74494664426', help='NineKey digits or confirmed full syllables')
    args = parser.parse_args()
    paths = [OUT/'native', OUT/'native/bin', BASE/'windows-sdk/bin', BASE/'msys2/clang64/bin']
    directories = [os.add_dll_directory(str(p)) for p in paths]
    dll = C.CDLL(str(OUT/'native/libmature_session_bridge.dll'))
    P, N, G = C.c_void_p, C.c_size_t, C.c_uint64
    signatures = {
        'create': ([C.c_char_p]*3, P), 'destroy': ([P], None),
        'set_correction': ([P, C.c_int], C.c_int), 'type': ([P, C.c_char_p], C.c_int),
        'clear': ([P], C.c_int), 'generation': ([P], G), 'count': ([P], N),
        'text': ([P, C.c_int, N, P, N], N), 'candidate_pinyin': ([P, N, G, P, N], N),
        'candidate_end': ([P, N], N), 'select': ([P, N, G], C.c_int),
        'selected_length': ([P], N), 'backspace': ([P], C.c_int),
        'ack_commit': ([P, C.c_int], C.c_int), 'save': ([P, C.c_char_p], C.c_int),
        'error': ([P, N], N),
    }
    f = {}
    for name, (types, result) in signatures.items():
        func = getattr(dll, 'fm_'+name)
        func.argtypes, func.restype = types, result
        f[name] = func

    def error():
        n = f['error'](None, 0)
        b = C.create_string_buffer(n)
        f['error'](b, n)
        return b.value.decode('utf-8')

    def ensure(ok):
        if not ok: raise RuntimeError(error() or 'contract failed')

    def new(user=None):
        s = f['create'](str(BASE/'native-data/sc.dict').encode(), str(BASE/'native-data/zh_CN.lm').encode(),
                        str(user).encode() if user else None)
        ensure(s)
        ensure(f['set_correction'](s, 3))
        return s

    def read(function, *values):
        n = function(*values, None, 0)
        ensure(n)
        b = C.create_string_buffer(n)
        ensure(function(*values, b, n))
        return b.value.decode('utf-8')

    def text(s, field): return read(f['text'], s, field, 0)

    def pool(s):
        generation = f['generation'](s)
        return [{'text': read(f['text'], s, 3, i),
                 'pinyin': read(f['candidate_pinyin'], s, i, generation),
                 'end': f['candidate_end'](s, i)} for i in range(f['count'](s))]

    checks, samples = [], []
    def check(name, ok):
        checks.append({'name': name, 'passed': bool(ok)})

    s = new()
    try:
        for letters in ['shixiong', 'shixionghao', 'nihao', 'jintiantianqi', 'bijiaoqiang', 'zhongguoren']:
            raw = letters.translate(KEYS)
            ensure(f['clear'](s))
            started = time.perf_counter()
            ensure(f['type'](s, raw.encode()))
            elapsed = (time.perf_counter()-started)*1000
            values = pool(s)
            samples.append({'raw': raw, 'preedit': text(s, 1), 'milliseconds': elapsed,
                            'count': len(values), 'candidates': values[:12]})
            check(letters+'-candidates', bool(values))
            check(letters+'-reading-key-alignment', all(
                c['pinyin'].replace("'", '').translate(KEYS) == raw[:c['end']] for c in values))
            check(letters+'-preedit-path', not values or
                  text(s, 1).replace(' ', '').replace("'", '') == values[0]['pinyin'].replace("'", ''))
        ensure(f['clear'](s))
        raw = 'shixionghao'.translate(KEYS)
        ensure(f['type'](s, raw.encode()))
        values = pool(s)
        index = next((i for i,c in enumerate(values) if c['text'] == '师兄'), None)
        check('prefix-shixiong-present', index is not None)
        if index is not None:
            generation = f['generation'](s)
            ensure(f['select'](s, index, generation))
            check('prefix-consumption-and-tail', f['selected_length'](s)==8 and text(s,0)[8:]=='426')
            check('stale-selection-rejected', not f['select'](s,0,generation))
            ensure(f['backspace'](s))
            check('undo-preserves-raw', f['selected_length'](s)==0 and text(s,0)==raw)
        # Confirmed letters constrain only the selected syllables, digits remain ambiguous.
        ensure(f['clear'](s)); ensure(f['type'](s,b"shi'xiong'426"))
        check('confirmed-reading', any(c['text']=='师兄' for c in pool(s)))
        # Both keyboard modes use the same engine and dictionary in the same binary.
        ensure(f['clear'](s)); ensure(f['set_correction'](s,2)); ensure(f['type'](s,b'nihao'))
        check('full-keyboard-still-works', pool(s)[0]['text']=='你好')
        ensure(f['clear'](s))
        check('full-keyboard-rejects-ninekey', not f['type'](s,b'64426') and text(s,0)=='')
    finally:
        f['destroy'](s)
    with tempfile.TemporaryDirectory(prefix='ninekey-learning-') as user:
        s = new()
        try:
            raw = 'shixiong'.translate(KEYS)
            for _ in range(5):
                ensure(f['type'](s,raw.encode()))
                values = pool(s)
                index = next((i for i,c in enumerate(values) if c['text']=='师兄'), None)
                if index is None:
                    check('learning-target-present', False)
                    ensure(f['clear'](s))
                    break
                ensure(f['select'](s,index,f['generation'](s)))
                ensure(f['ack_commit'](s,1))
            ensure(f['save'](s,user.encode()))
        finally: f['destroy'](s)
        s = new(user)
        try:
            ensure(f['type'](s,raw.encode()))
            values = pool(s)
            check('learning-reload', values[0]['text']=='师兄')
            samples.append({'stage':'after-learning-short', 'preedit':text(s,1), 'candidates':values[:12]})
            ensure(f['clear'](s)); ensure(f['type'](s,'shixionghao'.translate(KEYS).encode()))
            extension = pool(s)
            samples.append({'stage':'after-learning-extension', 'preedit':text(s,1), 'candidates':extension[:12]})
            check('learned-short-word-in-extension', extension[0]['text']=='师兄好' and text(s,1)=='shi xiong hao')
        finally: f['destroy'](s)
    s = new()
    try:
        ensure(f['type'](s,args.input.encode()))
        demo = {'raw':text(s,0), 'preedit':text(s,1), 'candidates':pool(s)[:20]}
    finally: f['destroy'](s)
    report = {'checks':checks, 'samples':samples, 'demo':demo,
              'scope':'Windows-hosted native prototype; not an Android APK'}
    (OUT/'results.json').write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8')
    print(json.dumps({'passed':sum(c['passed'] for c in checks), 'total':len(checks),
                      'failures':[c for c in checks if not c['passed']],
                      'demo':demo,'report':str(OUT/'results.json')},ensure_ascii=True,indent=2))
    raise SystemExit(0 if all(c['passed'] for c in checks) else 1)


if __name__ == '__main__': main()
