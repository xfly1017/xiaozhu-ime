"""Preserve installed APK and non-sensitive version receipt; never export private app data."""
from pathlib import Path
import subprocess,hashlib,json
ROOT=Path(__file__).resolve().parents[1]
OUT=ROOT.parent/'Zhu-IME/.artifacts/before-mature-104';OUT.mkdir(exist_ok=True)
ADB='D:/dev/android-sdk/platform-tools/adb.exe'
def adb(*args):return subprocess.check_output([ADB,'-s','UJK0220525014607',*args],timeout=60)
path=adb('shell','pm','path','co.heyin.focusime').decode().strip().removeprefix('package:')
target=OUT/'installed-103.apk'
if not target.exists():
    target.write_bytes(adb('exec-out','cat',path))
    (OUT/'receipt.json').write_text(json.dumps({'sha256':hashlib.sha256(target.read_bytes()).hexdigest(),'source':'installed package before mature migration; no private data exported'},indent=2),encoding='utf-8')
print(target)
