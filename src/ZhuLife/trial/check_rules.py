"""Exercise both native candidate paths with disposable user directories."""
import ctypes as c
import os
from pathlib import Path
import shutil
import sys
from rebuild_rime import Traits

CASES = {
    'lve': ['略', '掠'], 'lue': ['略', '掠'], 'nve': ['虐', '疟'], 'nue': ['虐', '疟'],
    'yin hang': ['银行'], 'xing zou': ['行走'], 'chong qing': ['重庆'],
    'zhong liang': ['重量'], 'ni hao': ['你好'], 'zhong guo': ['中国'],
    'lu': ['路'], 'lv': ['绿'], 'nu': ['怒'], 'nv': ['女'],
    'zhon guo': ['中国'], 'ni hoa': ['你好'], 'zhogn guo': ['中国'],
}


class Iterator(c.Structure):
    _fields_ = [('ptr', c.c_void_p), ('index', c.c_int), ('text', c.c_char_p),
                ('comment', c.c_char_p), ('reserved', c.c_void_p)]


def desktop(out, candidate=None, prepare=None):
    user = out / 'desktop'
    user.mkdir(exist_ok=prepare is not None)
    if prepare:
        prepare(user)
    live = Path(os.environ['APPDATA']) / 'Rime/build'
    build = candidate or live
    for folder in ('lua', 'opencc'):
        shutil.copytree(live.parent / folder, user / folder, dirs_exist_ok=True)
    (user / 'build').mkdir(exist_ok=True)
    for path in [*live.glob('radical_pinyin.*'), *build.iterdir()]:
        if path.name.startswith(('rime_ice.', 'melt_eng.', 'radical_pinyin.', 'default.yaml')):
            shutil.copyfile(path, user / 'build' / path.name)
    dll = c.CDLL('C:/Program Files/XiaozhuIME/rime.dll')
    traits = Traits(c.sizeof(Traits)-4, b'C:/Program Files/XiaozhuIME/data', bytes(user),
                    app=b'rime.rules', level=2, log=bytes(user))
    dll.RimeSetup(c.byref(traits))
    if prepare:
        dll.RimeDeployerInitialize(c.byref(traits))
    dll.RimeInitialize(c.byref(traits))
    dll.RimeCreateSession.restype = c.c_size_t
    sid = c.c_size_t(dll.RimeCreateSession())
    if not sid.value or not dll.RimeSelectSchema(sid, b'rime_ice'):
        raise RuntimeError('rime_ice')

    def query(code):
        dll.RimeClearComposition(sid)
        dll.RimeSimulateKeySequence(sid, code.encode())
        it = Iterator()
        results = []
        if dll.RimeCandidateListBegin(sid, c.byref(it)):
            try:
                while len(results)<64 and dll.RimeCandidateListNext(c.byref(it)):
                    results.append(it.text.decode())
            finally:
                dll.RimeCandidateListEnd(c.byref(it))
        return results
    return dll, sid, query


def main(out):
    lib = c.CDLL(str(out/'trial.dll'))
    lib.probe.restype = c.c_char_p
    def step(key):
        data = lib.probe(key, bytes(out/'user')).decode()
        if data.startswith('!'):
            raise RuntimeError(data)
        return data.split('\n')

    candidate = Path(sys.argv[2]) if len(sys.argv)>2 else None
    dll, sid, query = desktop(out, candidate)
    failures = []
    try:
        for py, expected in CASES.items():
            code = py.replace(' ', '')
            win = query(code)
            step(0)
            for ch in code:
                rows = step(int('22233344455566677778889999'[ord(ch)-97]))
            options = rows[3].split()
            phone = rows[4:28]
            groups = {'Windows': win, 'T9': phone}
            if py not in ('zhon guo', 'ni hoa', 'zhogn guo'):
                first = {'lue':'lve', 'nue':'nve'}.get(code, py.split()[0])
                groups['selected'] = (step(100+options.index(first))[4:28]
                                      if first in options else [])
            for label, candidates in groups.items():
                missing = set(expected).difference(candidates)
                if missing:
                    failures.append((py, label, sorted(missing)))
            if code in ('lu','lv','nu','nv') and groups['selected'][:1] != expected:
                failures.append((py, 'selected first', groups['selected'][:1]))
            if code in ('lv','nv'):
                extra = '略掠' if code=='lv' else '虐疟'
                for label in ('Windows','selected'):
                    if set(extra).intersection(groups[label]):
                        failures.append((code,label,groups[label][:12]))
                if set(extra).intersection(phone):
                    failures.append((code,'direct',phone))
                if set(extra).intersection(query(code[0]+'u')):
                    failures.append((code,'merged with u'))
        for selected in (False,True):
            step(0)
            for key in '583426':
                rows=step(int(key))
            if selected:
                rows=step(100+rows[3].split().index('lve'))
            tail=step(1000+rows[4:].index('略'))
            if tail[1]!='略' or tail[2].split('\t')[0]!='426' or step(1)[1:3]!=rows[1:3]:
                failures.append(('583426','undo',selected))
    finally:
        dll.RimeDestroySession(sid)
        dll.RimeFinalize()
        lib.finish()
    if failures:
        raise SystemExit(str(failures))
    print('Passed', len(CASES), 'paired cases')


if __name__ == '__main__':
    main(Path(sys.argv[1]))
