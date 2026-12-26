"""Check just the synthetic RC test entry in a disposable Windows session."""
from pathlib import Path
import subprocess
import sys
import tempfile
from check_rules import desktop

if len(sys.argv)==1:
    root=Path(__file__).resolve().parents[1]
    with tempfile.TemporaryDirectory(dir=root/'.artifacts') as tmp:
        for stage in ('before','import','after'):
            subprocess.run([sys.executable,'-X','utf8',__file__,stage],cwd=tmp,check=True)
    sys.exit()

out=Path.cwd()
if out.parent!=Path(__file__).resolve().parents[1]/'.artifacts':
    raise RuntimeError('Expected disposable directory')
def prepare(user):
    (user/'installation.yaml').write_text(
        f'installation_id: probe\nsync_dir: "{(out/"sync").as_posix()}"\n','utf8')

stage=sys.argv[1]
lib,sid,query=desktop(out,prepare=prepare)
try:
    words=query('mihao')
    print(stage,words.index('米好')+1 if '米好' in words else None)
    if stage=='import':
        import os
        from windows_rime_sync import counts
        path,=(Path(os.environ['APPDATA'])/'Rime/sync').glob('*/rime_ice.userdb.txt')
        n=counts(path)['米好\tmi hao']
        assert n>0
        dest=out/'sync/remote'
        dest.mkdir(parents=True)
        (dest/'rime_ice.userdb.txt').write_text(
            '# Rime user dictionary\n#@/db_name\trime_ice\n#@/db_type\tuserdb\n'
            f'#@/tick\t1\n#@/user_id\tremote\nmi hao \t米好\tc={n} d=1 t=1\n','utf8')
        lib.RimeDestroySession(sid)
        sid=None
        assert lib.RimeSyncUserData()
        lib.RimeJoinMaintenanceThread()
    elif stage=='after':
        assert '米好' in words[:24]
finally:
    if sid:
        lib.RimeDestroySession(sid)
    lib.RimeFinalize()
