"""Isolated x64 probe for the local VS2022 Xime build."""
from pathlib import Path
import re
import subprocess
import tempfile
import ctypes
import sys
import shutil

root = Path(__file__).resolve().parent
base = root / ".artifacts/rime-migration"
build = base / "build-librime-t9"
out = Path(tempfile.mkdtemp(dir=root / ".artifacts", prefix="t9-"))
print(out, flush=True)
src = build / "src"
flags = (build / "plugins/t9/rime-t9-objs.dir/Release/rime-t9-objs.tlog/CL.command.1.tlog").read_text("utf16").splitlines()[1]
flags = re.sub(r'/F[od]"[^"]+"', '', flags.rsplit(' ', 1)[0])
learning = any(key in sys.argv for key in ('--learning', '--rules', '--sync', '--encrypted'))
source = root/'t9_trial.cpp'
if learning:
    source = root/'trial/bridge.cc'
    flags += ' /DHOST_CHECK /EHsc /Fot9_trial.obj'
(out / 'cc.rsp').write_text(flags + f' "{source}"', 'utf8')
lines = (src / "rime.dir/Release/rime.tlog/link.command.1.tlog").read_text("utf16").splitlines()[1:]
lines[0] = re.sub(r'/(OUT|PDB|IMPLIB):"[^"]+"', '', lines[0]).replace("RIME.DIR\\", str(src) + "\\RIME.DIR\\")
lines = [str(src / x) if x.startswith("RIME.DIR") else x.replace("..\\", str(build) + "\\") for x in lines]
(out / 'link.rsp').write_text('\n'.join(lines) + '\nt9_trial.obj /OUT:trial.dll /PDB:trial.pdb /IMPLIB:trial.lib', 'utf8')
subprocess.run(['cmd.exe', '/d', '/c', r'D:\dev\VS2022\VC\Auxiliary\Build\vcvars64.bat && cl @cc.rsp && link @link.rsp'], cwd=out, check=True)
user = out / "user"
user.mkdir()
if learning:
    shutil.copytree(root/'.artifacts/droid9/assets/dict',user/'build')
    if '--encrypted' in sys.argv:
        subprocess.run([sys.executable, '-X', 'utf8', root/'trial/check_encrypted_sync.py', out], check=True)
        sys.exit()
    if '--sync' in sys.argv:
        subprocess.run([sys.executable, '-X', 'utf8', root/'trial/check_sync.py', out], check=True)
        sys.exit()
    if '--rules' in sys.argv:
        subprocess.run([sys.executable, '-X', 'utf8', root/'trial/check_rules.py', out], check=True)
        sys.exit()
    for stage in ('reject','learn','restart'):
        subprocess.run([sys.executable, '-X', 'utf8',root/'trial/check_learning.py',out,stage],check=True)
    sys.exit()
(user / "default.custom.yaml").write_text("patch:\n  schema_list:\n    - schema: t9\n", "utf8")
lib = ctypes.CDLL(str(out / 'trial.dll'))
raise SystemExit(lib.trial(bytes(base / "shared-ice"), bytes(user)))
