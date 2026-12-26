"""Configure an isolated arm64 build, explicitly excluding Windows target packages."""
import argparse
import json
import os
from pathlib import Path
import subprocess

parser=argparse.ArgumentParser()
parser.add_argument('--dest',help='NineKey tree that contains bridge/ and libime/. Default is the production prototype.')
parser.add_argument('--build',help='CMake build directory. Default is dest/android-arm64.')
parser.add_argument('--deps',help='Prebuilt Android dependency prefix. Default is dest/android-deps/arm64-v8a.')
parser.add_argument('--libime',help='libime source tree. Default is dest/libime. The tree is not copied.')
options=parser.parse_args()

ROOT=Path(__file__).resolve().parents[1]
BASE=ROOT/'build/mature-engine-baseline'
OUT=Path(options.dest).resolve() if options.dest else BASE/'ninekey-prototype'
SDK=Path('D:/dev/android-sdk')
NDK=SDK/'ndk/28.2.13676358'
PREFIX=Path(options.deps).resolve() if options.deps else OUT/'android-deps/arm64-v8a'
PREFIX.mkdir(parents=True,exist_ok=True)
cmake='D:/dev/VS2022/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe'
ninja='D:/dev/VS2022/Common7/IDE/CommonExtensions/Microsoft/CMake/Ninja/ninja.exe'
bridge=OUT/'bridge'
app=ROOT.parent/'Zhu-IME/tools/mature-prototype'
jni_cmake=bridge/'prototype-jni.cmake'
jni_cmake.write_text('''add_library(mature_prototype_jni SHARED "'''+(app/'jni.cpp').as_posix()+'''")
target_include_directories(mature_prototype_jni PRIVATE "'''+bridge.as_posix()+'''")
target_link_libraries(mature_prototype_jni PRIVATE mature_session_bridge)
target_compile_features(mature_prototype_jni PRIVATE cxx_std_20)
add_library(focus_mature_android SHARED "'''+(ROOT.parent/'Zhu-IME/app/src/main/cpp/mature_android_jni.cpp').as_posix()+'''")
target_include_directories(focus_mature_android PRIVATE "'''+bridge.as_posix()+'''")
target_link_libraries(focus_mature_android PRIVATE mature_session_bridge)
target_compile_features(focus_mature_android PRIVATE cxx_std_20)
''',encoding='utf-8')
cmake_path=bridge/'CMakeLists.txt'
text=cmake_path.read_text(encoding='utf-8')
if 'prototype-jni.cmake' not in text:
    cmake_path.write_text(text+'\nif(ANDROID)\ninclude(prototype-jni.cmake)\nendif()\n',encoding='utf-8')
build_dir=Path(options.build).resolve() if options.build else OUT/'android-arm64'
command=[cmake,'-S',str(bridge),'-B',str(build_dir),'-G','Ninja',
    '-DLIBIME_SOURCE_DIR='+str(Path(options.libime).resolve() if options.libime else OUT/'libime'),'-DFM_EXPERIMENTAL_EDIT_GRAPH=ON',
    '-DCMAKE_TOOLCHAIN_FILE='+str(NDK/'build/cmake/android.toolchain.cmake'),
    '-DANDROID_ABI=arm64-v8a','-DANDROID_PLATFORM=android-26','-DANDROID_STL=c++_shared',
    '-DCMAKE_BUILD_TYPE=Release','-DCMAKE_MAKE_PROGRAM='+ninja,
    '-DCMAKE_CXX_FLAGS=-fexperimental-library',
    '-DCMAKE_PREFIX_PATH='+str(PREFIX),'-DCMAKE_FIND_ROOT_PATH='+str(PREFIX),'-DECM_DIR='+str(BASE/'msys2/clang64/share/ECM/cmake'),
    '-DENABLE_TEST=OFF','-DENABLE_DATA=OFF','-DENABLE_TOOLS=OFF','-DBUILD_SHARED_LIBS=ON']
env=dict(os.environ)
env.pop('PKG_CONFIG_PATH',None)
env['PKG_CONFIG_LIBDIR']=str(PREFIX/'lib/pkgconfig')
env['PATH']=str(BASE/'msys2/clang64/bin')+';'+env.get('PATH','')
run=subprocess.run(command,env=env,capture_output=True,text=True,encoding='utf-8',errors='replace',timeout=90)
log=run.stdout+run.stderr
(OUT/'android-configure.log').write_text(log,encoding='utf-8')
report={'command':command,'returncode':run.returncode,'ndk':str(NDK),'target_prefix':str(PREFIX),
        'status':'configured' if run.returncode==0 else 'blocked-at-configuration',
        'log':str(OUT/'android-configure.log'),
        'required_target_dependencies':['Fcitx5Utils','Boost::iostreams','Zstd'],
        'windows_target_packages_allowed':False}
(OUT/'android-configure.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
print(log[-4500:])
raise SystemExit(run.returncode)
