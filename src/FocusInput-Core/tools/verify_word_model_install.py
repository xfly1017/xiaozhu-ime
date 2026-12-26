"""Check only packaged binaries/model digests, not private user learning data."""
import hashlib,io,json,subprocess,zipfile
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
def adb(*args):return subprocess.check_output(['adb','-s','UJK0220525014607',*args])
apk=adb('shell','pm','path','co.heyin.focusime').decode().strip().split('package:')[1]
installed_bytes=adb('exec-out','cat',apk)
installed=zipfile.ZipFile(io.BytesIO(installed_bytes))
local_path=ROOT.parent/'Zhu-IME/app/build/outputs/apk/debug/app-debug.apk'
local=zipfile.ZipFile(local_path)
installed_digest=hashlib.sha256(installed_bytes).hexdigest()
if installed_digest!=hashlib.file_digest(local_path.open('rb'),'sha256').hexdigest():
 raise ValueError('installed complete APK differs from local build')
print('Android complete APK verified SHA-256',installed_digest)
for name in ['assets/ime/word-model.bin','lib/arm64-v8a/libzhu_ime_core.so']:
 left=hashlib.sha256(installed.read(name)).hexdigest();right=hashlib.sha256(local.read(name)).hexdigest()
 if left!=right:raise ValueError('installed APK mismatch: '+name)
 print('Android verified',name,left)
model=local.getinfo('assets/ime/word-model.bin')
print('APK bytes',local_path.stat().st_size,'model compressed bytes',model.compress_size,'model raw bytes',model.file_size)
source=ROOT.parent/'FocusInput-Windows/resources/dictionary/word-model.bin'
system=Path(r'C:\Program Files\FocusInput\resources\share\word-model.bin')
if hashlib.file_digest(source.open('rb'),'sha256').hexdigest()!=hashlib.file_digest(system.open('rb'),'sha256').hexdigest():raise ValueError('Windows model mismatch')
print('Windows model verified',system.stat().st_size)
