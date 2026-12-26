"""Stage versioned mature assets and arm64 shared libraries for the existing IME."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import sys
import re
import subprocess
from run_android_mature_probe import OUT,BASE,NDK
parser=argparse.ArgumentParser()
parser.add_argument('--from-build',help='Android CMake build directory for an isolated stage.')
parser.add_argument('--output',help='Isolated stage directory. Refuses to write into the product tree.')
parser.add_argument('--dependency-dir', action='append', default=[], help='Additional Android target library directory.')
stage_options=parser.parse_args()
ROOT=Path(__file__).resolve().parents[1]
APP=ROOT.parent/'Zhu-IME/app'
if stage_options.output:
    output=Path(stage_options.output)
    product=APP.resolve()
    if product==output.resolve() or product in output.resolve().parents:
        raise SystemExit('isolated stage must not write into the Android product tree')
    assets=output/'assets'; assets.mkdir(parents=True,exist_ok=True)
    native=output/'jniLibs/arm64-v8a'; native.mkdir(parents=True,exist_ok=True)
    build_root=Path(stage_options.from_build)
else:
    assets=APP/'src/main/assets/ime/mature';assets.mkdir(exist_ok=True)
    native=APP/'src/main/jniLibs/arm64-v8a';native.mkdir(parents=True,exist_ok=True)
    build_root=OUT/'android-arm64'
    output=OUT
manifest=[]
for name in ['sc.dict','zh_CN.lm']:
    source=BASE/'native-data'/name
    shutil.copy2(source,assets/name)
    manifest.append(hashlib.sha256(source.read_bytes()).hexdigest()+' '+name)
(assets/'assets.sha256').write_text('\n'.join(manifest)+'\n',encoding='utf-8')
files={'libfocus_mature_android.so':build_root/'libfocus_mature_android.so',
       'libmature_session_bridge.so':build_root/'libmature_session_bridge.so'}
dep_dirs=[build_root/'bin', OUT/'android-deps/arm64-v8a/lib']
dep_dirs.extend(Path(item) for item in stage_options.dependency_dir)
for folder in dep_dirs:
    if folder.exists():
        for path in folder.glob('*.so'):files[path.name]=path
files['libc++_shared.so']=NDK/'toolchains/llvm/prebuilt/windows-x86_64/sysroot/usr/lib/aarch64-linux-android/libc++_shared.so'
readelf=NDK/'toolchains/llvm/prebuilt/windows-x86_64/bin/llvm-readelf.exe'
system_libraries={'libc.so','libm.so','libdl.so','liblog.so','libandroid.so','libz.so'}
needed={}
pending=list(files)
while pending:
    name=pending.pop()
    path=files[name]
    detail=subprocess.check_output([str(readelf),'-h','-d',str(path)],text=True,encoding='utf-8')
    if not re.search(r'Machine:\s+AArch64',detail):
        raise SystemExit('non-arm64 staged library: '+str(path))
    dependencies=re.findall(r'\(NEEDED\).*?\[([^]]+)\]',detail)
    needed[name]=dependencies
    for dependency in dependencies:
        if dependency in system_libraries or dependency in files:
            continue
        source=next((folder/dependency for folder in dep_dirs if (folder/dependency).is_file()),None)
        if source is None:
            raise SystemExit('unresolved Android dependency: '+name+' -> '+dependency)
        files[dependency]=source
        pending.append(dependency)
for name,path in files.items():
    if not path.is_file():
        raise SystemExit('missing staged library: '+str(path))
    shutil.copy2(path,native/name)
report={'assets':manifest,'libraries':{name:hashlib.sha256((native/name).read_bytes()).hexdigest() for name in files},
        'isolated':bool(stage_options.output),'needed':needed,'systemLibraries':sorted(system_libraries)}
(output/'product-staged.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
print('Staged',len(files),'arm64 libraries and two model assets')
