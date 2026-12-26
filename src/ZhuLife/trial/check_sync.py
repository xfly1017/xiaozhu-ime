"""Two isolated Rime installations sharing only a disposable sync folder."""
import ctypes as c
from pathlib import Path
import subprocess
import sys
from check_rules import desktop, Iterator

out = Path(sys.argv[1]).resolve()
if out.parent != Path(__file__).resolve().parents[1]/'.artifacts' or not out.name.startswith('t9-'):
    raise ValueError('Expected isolated probe directory')


def prepare(user):
    config = user/'installation.yaml'
    if not config.exists():
        config.write_text(f'installation_id: {user.name}\nsync_dir: "{(out/"exchange").as_posix()}"\n','utf8')


def phone(stage):
    user = out/'user'
    prepare(user)
    lib = c.CDLL(str(out/'trial.dll'))
    lib.probe.restype = c.c_char_p
    def step(key):
        result = lib.probe(key,bytes(user)).decode()
        if result.startswith('!'):
            raise RuntimeError(result)
        return result.split('\n')
    try:
        step(0)
        for digit in '94694664':
            rows = step(int(digit))
        print(stage, rows[4:10], flush=True)
        if stage in ('phone-learn','phone-relearn'):
            assert '殷重' not in rows[4:]
            if stage == 'phone-learn':
                assert '尹重' not in rows[4:]
            else:
                assert '尹重' in rows[4:28]
            rows = step(100+rows[3].split().index('yin'))
            rows = step(1000+rows[4:].index('殷'))
            assert step(1000+rows[4:].index('重'))[0]=='殷重'
            assert step(21)[0]=='1'
        elif stage in ('phone-delete','phone-remote-delete'):
            # Simulate delivery of the explicit deletion from this test run.
            if stage=='phone-delete':
                snapshot = (out/'exchange/desktop/rime_ice.userdb.txt').read_text('utf8')
                assert 'yin zhong \t殷重\tc=-' in snapshot
            if '殷重' in rows[4:]:
                assert lib.remove_probe('殷重'.encode(), b'yin zhong')
        elif stage == 'phone-check':
            assert '尹重' in rows[4:28]
            assert '殷重' in rows[4:28]
        else:
            assert lib.sync_probe()
    finally:
        lib.finish()


def windows(stage):
    lib, sid, query = desktop(out, prepare=prepare)
    try:
        words = query('yinzhong')
        print(stage, words[:6], flush=True)
        if stage=='win-before':
            assert '殷重' not in words and '尹重' not in words
        elif stage=='win-delete':
            assert lib.RimeDeleteCandidate(sid,words.index('殷重'))
        elif stage=='win-check':
            assert {'殷重','尹重'} <= set(words[:24])
        elif stage=='win-learn':
            assert '殷重' in words[:24]
            for word in ('尹','重'):
                index = words.index(word)
                assert lib.RimeSelectCandidate(sid,index)
                it = Iterator()
                words = []
                if lib.RimeCandidateListBegin(sid,c.byref(it)):
                    while len(words)<64 and lib.RimeCandidateListNext(c.byref(it)):
                        words.append(it.text.decode())
                    lib.RimeCandidateListEnd(c.byref(it))
        else:
            lib.RimeDestroySession(sid)
            sid = None
            assert lib.RimeSyncUserData()
            lib.RimeJoinMaintenanceThread()
    finally:
        if sid:
            lib.RimeDestroySession(sid)
        lib.RimeFinalize()


if len(sys.argv)==2:
    for stage in ('win-before','phone-learn','phone-sync','win-sync','win-learn',
                  'win-sync','phone-sync','phone-check','win-delete','win-sync',
                  'phone-sync','phone-delete','phone-sync','phone-sync','phone-relearn',
                  'phone-sync','win-sync','win-check'):
        subprocess.run([sys.executable,'-X','utf8',__file__,out,stage],cwd=out,check=True)
        if stage.endswith('-sync'):
            device = 'user' if stage.startswith('phone') else 'desktop'
            assert (out/'exchange'/device/'rime_ice.userdb.txt').is_file(),stage
    for device in ('user','desktop'):
        snapshot = (out/'exchange'/device/'rime_ice.userdb.txt').read_text('utf8')
        for word in ('殷重','尹重'):
            assert f'yin zhong \t{word}\t' in snapshot
    print('Bidirectional sync, deletion and relearning passed')
else:
    stage = sys.argv[2]
    (phone if stage.startswith('phone') else windows)(stage)
