"""Package the separately identified scratchpad app, never the production IME."""
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
from run_android_mature_probe import OUT, BASE, NDK

ROOT=Path(__file__).resolve().parents[1]
ANDROID=ROOT.parent/'Zhu-IME'
PROJECT=ANDROID/'tools/mature-prototype'
cmake='D:/dev/VS2022/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe'
with (OUT/'android-jni-build.log').open('w',encoding='utf-8') as log:
    result=subprocess.run([cmake,'--build',str(OUT/'android-arm64'),'--target','mature_prototype_jni','-j','4'],stdout=log,stderr=subprocess.STDOUT)
if result.returncode:
    print((OUT/'android-jni-build.log').read_text(encoding='utf-8')[-5000:]);raise SystemExit(result.returncode)
staged=PROJECT/'build/staged'
native=staged/'jniLibs/arm64-v8a';native.mkdir(parents=True,exist_ok=True)
assets=staged/'assets';assets.mkdir(exist_ok=True)
files={}
for folder in [OUT/'android-arm64',OUT/'android-arm64/bin',OUT/'android-deps/arm64-v8a/lib']:
    for path in folder.glob('*.so'):
        if path.is_file():files[path.name]=path
files['libc++_shared.so']=NDK/'toolchains/llvm/prebuilt/windows-x86_64/sysroot/usr/lib/aarch64-linux-android/libc++_shared.so'
for name,path in files.items():shutil.copy2(path,native/name)
for name in ['sc.dict','zh_CN.lm']:shutil.copy2(BASE/'native-data'/name,assets/name)
(PROJECT/'local.properties').write_text('sdk.dir=D:/dev/android-sdk\n',encoding='utf-8')
with (OUT/'android-apk-build.log').open('w',encoding='utf-8') as log:
    result=subprocess.run([str(ANDROID/'gradlew.bat'),'-p',str(PROJECT),':app:testDebugUnitTest',':app:assembleDebug','--offline'],cwd=ANDROID,stdout=log,stderr=subprocess.STDOUT)
if result.returncode:
    print((OUT/'android-apk-build.log').read_text(encoding='utf-8')[-6000:]);raise SystemExit(result.returncode)
apk=PROJECT/'app/build/outputs/apk/debug/app-debug.apk'
report={'apk':str(apk),'sha256':hashlib.sha256(apk.read_bytes()).hexdigest(),'application_id':'co.heyin.focusime.prototype',
        'native_libraries':{name:hashlib.sha256(path.read_bytes()).hexdigest() for name,path in files.items()},
        'scope':'isolated scratchpad plus opt-in experimental IME; production IME and data unchanged'}
(OUT/'android-apk.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
print(json.dumps(report,indent=2))
