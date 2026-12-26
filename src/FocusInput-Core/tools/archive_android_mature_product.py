"""Archive the verified local release APK and synthetic verification receipts."""
import hashlib,json,shutil,xml.etree.ElementTree as ET
from pathlib import Path
from run_android_mature_probe import ROOT,OUT
app=ROOT.parent/'Zhu-IME'
reports=['product104-verification.json','product104-learning-verification.json','android-product-learning-native.json']
for name in reports:
    report=json.loads((OUT/name).read_text(encoding='utf-8'))
    if not all(report['checks'].values()):raise RuntimeError('verification did not pass: '+name)
apk=app/'app/build/outputs/apk/release/app-release.apk'
sha=hashlib.sha256(apk.read_bytes()).hexdigest()
if json.loads((OUT/reports[0]).read_text(encoding='utf-8'))['apk_sha256']!=sha:raise RuntimeError('APK changed after verification')
archive=app/'.artifacts/android-1.0.4-mature';archive.mkdir(parents=True,exist_ok=True)
shutil.copy2(apk,archive/'focus-ime-1.0.4-arm64.apk')
for name in reports:shutil.copy2(OUT/name,archive/name)
tests=[ET.parse(p).getroot() for p in (app/'app/build/test-results/testDebugUnitTest').glob('TEST-*.xml')]
receipt={'version':'1.0.4','versionCode':5,'abi':'arm64-v8a','minSdk':26,'apk_sha256':sha,
    'unit_tests':{key:sum(int(t.get(key,'0')) for t in tests) for key in ['tests','failures','errors','skipped']},
    'signing':'existing local debug signing; not public distribution','reports':reports}
(archive/'receipt.json').write_text(json.dumps(receipt,indent=2),encoding='utf-8')
print(json.dumps(receipt,indent=2))
