"""Archive only release artifacts and bounded evidence, never learning documents."""
from pathlib import Path
import hashlib,json,shutil,subprocess,winreg,xml.etree.ElementTree as ET
from run_android_mature_probe import ROOT,OUT,ADB,SERIAL
android=ROOT.parent/'Zhu-IME';windows=ROOT.parent/'FocusInput-Windows'
archive=android/'.artifacts/android-1.0.5-mature-sync';archive.mkdir(parents=True,exist_ok=True)
apk=android/'app/build/outputs/apk/release/app-release.apk'
digest=lambda path:hashlib.sha256(path.read_bytes()).hexdigest()
remote=subprocess.check_output([ADB,'-s',SERIAL,'shell','pm','path','co.heyin.focusime'],timeout=30).decode().strip().removeprefix('package:')
installed=subprocess.check_output([ADB,'-s',SERIAL,'shell','sha256sum',remote],timeout=30).decode().split()[0]
if installed!=digest(apk):raise RuntimeError('installed Android APK differs')
shutil.copy2(apk,archive/'focus-ime-1.0.5-arm64.apk')
reports=[OUT/'mature-learning-sync-contract.json',OUT/'android-product-learning-native.json',OUT/'shared-phrase-ninekey-verification.json',
         windows/'build-mature-adapter/mature-sync-live.json',windows/'build-mature-adapter/mature-synced-recall.json',windows/'build-mature-adapter/mature-cross-device-deletion.json',windows/'build-mature-adapter/mature-cross-device.json']
for path in reports:shutil.copy2(path,archive/path.name)
verification=max((windows/'build-mature-adapter').glob('production-verify-*/results.json'),key=lambda p:p.stat().st_mtime)
shutil.copy2(verification,archive/'windows-production-verification.json')
tests=[ET.parse(p).getroot() for p in (android/'app/build/test-results/testDebugUnitTest').glob('TEST-*.xml')]
registration=[];prepared={}
regpath=r'SOFTWARE\Classes\CLSID\{7F3A1C42-9B5E-4D18-9A2F-6C8D1E4B7735}\InprocServer32'
for arch,folder,view in [('x64','build-mature-production',winreg.KEY_WOW64_64KEY),('x86','build-mature-production-x86',winreg.KEY_WOW64_32KEY)]:
    binary=windows/folder/'bin'
    prepared[arch]={'tsfSha256':digest(binary/'focus_tsf.dll'),'bridgeSha256':digest(binary/'resources/share/mature/runtime/libmature_session_bridge.dll'),'managementSha256':digest(binary/'management/focus-quick-transfer.exe')}
    for label,hive in [('HKCU',winreg.HKEY_CURRENT_USER),('HKLM',winreg.HKEY_LOCAL_MACHINE)]:
        with winreg.OpenKey(hive,regpath,0,winreg.KEY_READ|view) as key:path=Path(winreg.QueryValueEx(key,'')[0])
        bridge=path.parent/'resources/share/mature/runtime/libmature_session_bridge.dll'
        management=path.parent/'management/focus-quick-transfer.exe'
        tsf_ok=path.is_file() and digest(path)==prepared[arch]['tsfSha256']
        bridge_ok=bridge.is_file() and digest(bridge)==prepared[arch]['bridgeSha256']
        management_ok=management.is_file() and digest(management)==prepared[arch]['managementSha256']
        registration.append({'arch':arch,'hive':label,'path':str(path),'matchesPrepared':tsf_ok and bridge_ok and management_ok,
                             'runtimeMatchesPrepared':bridge_ok,'managementMatchesPrepared':management_ok})
receipt={'android':{'version':'1.0.5','versionCode':6,'sha256':installed,'installedMatchesBuild':True,
                    'tests':{key:sum(int(t.get(key,'0')) for t in tests) for key in ['tests','failures','errors','skipped']}},
         'windowsPrepared':prepared,'windowsRegistration':registration,'windowsInstallComplete':all(x['matchesPrepared'] for x in registration),
         'server':'mature-learning endpoint deployed; on-host database/source/rollback-container backups retained',
         'scope':'phone production installed; Windows installed runtime/account verified' if all(x['matchesPrepared'] for x in registration) else 'phone production installed; Windows staged checks only; formal installation pending'}
hosts=windows/'build-mature-adapter/installed-sync-hosts.json'
if hosts.exists():
    shutil.copy2(hosts,archive/hosts.name)
    receipt['windowsTsfHostsPassed']=all(x['exit']==0 for x in json.loads(hosts.read_text(encoding='utf-8'))['results'])
(archive/'receipt.json').write_text(json.dumps(receipt,indent=2),encoding='utf-8')
print(json.dumps(receipt,indent=2))
