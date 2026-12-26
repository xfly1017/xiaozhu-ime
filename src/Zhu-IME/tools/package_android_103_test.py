"""Preserve this local test release and verify its data-preserving installation."""
from pathlib import Path
import hashlib, json, shutil, subprocess, xml.etree.ElementTree as ET

root = Path(__file__).resolve().parents[1]
out = root / '.artifacts/android-1.0.3-20261102'
out.mkdir(parents=True, exist_ok=True)
serial = 'UJK0220525014607'
def adb(*args):
    return subprocess.check_output(['adb', '-s', serial, *args], text=True, encoding='utf-8').strip()
def digest(p):
    return hashlib.sha256(p.read_bytes()).hexdigest()
source = root / 'app/build/outputs/apk/debug/app-debug.apk'
metadata = json.loads(source.with_name('output-metadata.json').read_text(encoding='utf-8'))
assert metadata['elements'][0]['versionCode'] == 4
assert metadata['elements'][0]['versionName'] == '1.0.3'
apk = out / 'FocusIME-1.0.3-debug.apk'
if apk.exists() and digest(apk) != digest(source):
    raise RuntimeError('Archived 1.0.3 differs from current build; create a new version/package instead of overwriting installation evidence.')
shutil.copy2(source, apk)
before = adb('shell', 'pm', 'path', 'co.heyin.focusime').removeprefix('package:')
backup = out / 'previous-installed-base.apk'
if not backup.exists():
    adb('pull', before, str(backup))
default_before = adb('shell', 'settings', 'get', 'secure', 'default_input_method')
if adb('shell', 'sha256sum', before).split()[0] != digest(apk):
    print(adb('install', '-r', str(apk)))
after = adb('shell', 'pm', 'path', 'co.heyin.focusime').removeprefix('package:')
installed_hash = adb('shell', 'sha256sum', after).split()[0]
assert installed_hash == digest(apk)
default_after = adb('shell', 'settings', 'get', 'secure', 'default_input_method')
assert default_before == default_after
print(adb('shell', 'am', 'start', '-W', '-n', 'co.heyin.focusime/co.heyin.xiaozhu.ImeHomeActivity'))
pid = adb('shell', 'pidof', 'co.heyin.focusime')
assert pid
tests = [ET.parse(p).getroot() for p in (root/'app/build/test-results/testDebugUnitTest').glob('TEST-*.xml')]
counts = {k: sum(int(t.get(k, '0')) for t in tests) for k in ('tests', 'failures', 'errors', 'skipped')}
assert tests and counts['failures'] == counts['errors'] == 0
record = dict(version='1.0.3', versionCode=4, serial=serial, sha256=digest(apk),
    installedSha256=installed_hash, defaultIme=default_after, pid=pid, tests=counts,
    previousApkSha256=digest(backup), visualAcceptance='pending', dataPreservingInstall=True)
(out/'verification.json').write_text(json.dumps(record, ensure_ascii=False, indent=2), encoding='utf-8')
print(json.dumps(record, ensure_ascii=False, indent=2))
