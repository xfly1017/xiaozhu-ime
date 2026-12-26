"""Run arm64 proof of concept in a unique shell-owned directory, never app data."""
import hashlib
import json
from pathlib import Path
import subprocess
import uuid

ROOT=Path(__file__).resolve().parents[1]
BASE=ROOT/'build/mature-engine-baseline'
OUT=BASE/'ninekey-prototype'
NDK=Path('D:/dev/android-sdk/ndk/28.2.13676358')
ADB='D:/dev/android-sdk/platform-tools/adb.exe'
SERIAL='UJK0220525014607'
REMOTE='/data/local/tmp/focus-mature-ninekey-'+uuid.uuid4().hex

def adb(*args,check=True,timeout=90):
    return subprocess.run([ADB,'-s',SERIAL,*map(str,args)],capture_output=True,text=True,
        encoding='utf-8',errors='replace',check=check,timeout=timeout)

def main():
    native=OUT/'android-arm64'
    files={'probe':native/'mature_ninekey_device_probe',
           'libmature_session_bridge.so':native/'libmature_session_bridge.so',
           'libc++_shared.so':NDK/'toolchains/llvm/prebuilt/windows-x86_64/sysroot/usr/lib/aarch64-linux-android/libc++_shared.so',
           'sc.dict':BASE/'native-data/sc.dict','zh_CN.lm':BASE/'native-data/zh_CN.lm'}
    for folder in [native/'bin',OUT/'android-deps/arm64-v8a/lib']:
        for path in folder.glob('*.so*'):
            if path.is_file():files[path.name]=path
    for path in files.values():
        if not path.is_file():raise FileNotFoundError(path)
    adb('shell','mkdir','-p',REMOTE,REMOTE+'/learning')
    manifest={name:hashlib.sha256(path.read_bytes()).hexdigest() for name,path in files.items()}
    try:
        for name,path in files.items(): adb('push',path,REMOTE+'/'+name)
        adb('shell','chmod','700',REMOTE+'/probe')
        result=adb('shell','env','LD_LIBRARY_PATH='+REMOTE,REMOTE+'/probe',
                   REMOTE+'/sc.dict',REMOTE+'/zh_CN.lm',REMOTE+'/learning',check=False,timeout=180)
        report={'serial':SERIAL,'returncode':result.returncode,'stdout':result.stdout,'stderr':result.stderr,
                'files_sha256':manifest,'scope':'shell-owned temporary directory; no IME installation or private learning'}
        (OUT/'android-device-results.json').write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8')
        print(result.stdout)
        print(result.stderr)
        if result.returncode:raise SystemExit(result.returncode)
    finally:
        # Remove only this invocation's known files; no recursive removal.
        adb('shell','rm','-f',*[REMOTE+'/'+name for name in files],REMOTE+'/learning/learning.snapshot',check=False)
        adb('shell','rmdir',REMOTE+'/learning',REMOTE,check=False)

if __name__=='__main__':main()
