"""Bootstrap only native dependencies in the isolated Android prefix."""
import hashlib
import json
import os
from pathlib import Path
import subprocess
import shutil
import tarfile
import urllib.request

ROOT=Path(__file__).resolve().parents[1]
BASE=ROOT/'build/mature-engine-baseline'
OUT=BASE/'ninekey-prototype'
PREFIX=OUT/'android-deps/arm64-v8a'
SDK=Path('D:/dev/android-sdk')
NDK=SDK/'ndk/28.2.13676358'
CMAKE='D:/dev/VS2022/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe'
NINJA='D:/dev/VS2022/Common7/IDE/CommonExtensions/Microsoft/CMake/Ninja/ninja.exe'
COMMON=['-G','Ninja','-DCMAKE_TOOLCHAIN_FILE='+str(NDK/'build/cmake/android.toolchain.cmake'),
        '-DANDROID_ABI=arm64-v8a','-DANDROID_PLATFORM=android-26','-DANDROID_STL=c++_shared',
        '-DCMAKE_BUILD_TYPE=Release','-DCMAKE_MAKE_PROGRAM='+NINJA,'-DCMAKE_INSTALL_PREFIX='+str(PREFIX),
        '-DCMAKE_FIND_ROOT_PATH='+str(PREFIX),'-DCMAKE_CXX_FLAGS=-fexperimental-library']
env=dict(os.environ)
env['PATH']=str(BASE/'msys2/clang64/bin')+';'+env.get('PATH','')
env['PKG_CONFIG_LIBDIR']=str(PREFIX/'lib/pkgconfig')
env.pop('PKG_CONFIG_PATH',None)

def run(label,command):
    with (OUT/(label+'.log')).open('w',encoding='utf-8') as log:
        result=subprocess.run(command,env=env,stdout=log,stderr=subprocess.STDOUT)
    print(label,result.returncode,flush=True)
    if result.returncode:
        print((OUT/(label+'.log')).read_text(encoding='utf-8')[-5000:])
        raise SystemExit(result.returncode)

def main():
    sources=OUT/'dependency-sources'; sources.mkdir(exist_ok=True)
    archive=sources/'zstd-v1.5.7.tar.gz'
    url='https://codeload.github.com/facebook/zstd/tar.gz/refs/tags/v1.5.7'
    if not archive.exists():
        with urllib.request.urlopen(url,timeout=60) as response: archive.write_bytes(response.read())
    with tarfile.open(archive) as tar:
        license_text=tar.extractfile('zstd-1.5.7/LICENSE').read().decode('utf-8')
        if 'BSD' not in license_text or 'Redistribution' not in license_text: raise RuntimeError('unexpected Zstd license')
        if not (sources/'zstd-1.5.7').exists(): tar.extractall(sources,filter='data')
    manifest={'zstd':{'url':url,'sha256':hashlib.sha256(archive.read_bytes()).hexdigest(),
        'license':'BSD alternative; source LICENSE preserved','target':'arm64-v8a/android-26'}}
    (OUT/'android-dependency-sources.json').write_text(json.dumps(manifest,indent=2),encoding='utf-8')
    build=OUT/'android-zstd'
    run('android-zstd-configure',[CMAKE,'-S',str(sources/'zstd-1.5.7/build/cmake'),'-B',str(build),*COMMON,
        '-DZSTD_BUILD_PROGRAMS=OFF','-DZSTD_BUILD_TESTS=OFF','-DZSTD_BUILD_STATIC=OFF','-DZSTD_BUILD_SHARED=ON'])
    run('android-zstd-build',[CMAKE,'--build',str(build),'--target','install','-j','4'])
    # Same lightweight translation dependency used by upstream Android builds.
    receipt=sources/'libintl-revision.json'
    if not receipt.exists():
        request=urllib.request.Request('https://api.github.com/repos/j-jorge/libintl-lite/commits/master',headers={'User-Agent':'FocusInput-build-audit'})
        with urllib.request.urlopen(request,timeout=30) as response: receipt.write_bytes(response.read())
    revision=json.loads(receipt.read_text(encoding='utf-8'))['sha']
    archive=sources/('libintl-'+revision+'.tar.gz')
    url='https://codeload.github.com/j-jorge/libintl-lite/tar.gz/'+revision
    if not archive.exists():
        with urllib.request.urlopen(url,timeout=60) as response: archive.write_bytes(response.read())
    with tarfile.open(archive) as tar:
        license_text=tar.extractfile('libintl-lite-'+revision+'/LICENSE').read().decode('utf-8')
        if not license_text.startswith('Boost Software License'): raise RuntimeError('unexpected libintl license')
        if not (sources/('libintl-lite-'+revision)).exists(): tar.extractall(sources,filter='data')
    manifest['libintl-lite']={'url':url,'revision':revision,'sha256':hashlib.sha256(archive.read_bytes()).hexdigest(),'license':'BSL-1.0'}
    (OUT/'android-dependency-sources.json').write_text(json.dumps(manifest,indent=2),encoding='utf-8')
    wrapper=OUT/'android-intl-wrapper'; wrapper.mkdir(exist_ok=True)
    intl=sources/('libintl-lite-'+revision)
    (wrapper/'CMakeLists.txt').write_text('''cmake_minimum_required(VERSION 3.24)
project(IntlAndroid LANGUAGES CXX)
add_library(intl SHARED "'''+intl.as_posix()+'''/internal/libintl.cpp")
target_include_directories(intl PUBLIC "'''+intl.as_posix()+'''")
target_compile_features(intl PRIVATE cxx_std_11)
install(TARGETS intl LIBRARY DESTINATION lib)
install(FILES "'''+intl.as_posix()+'''/libintl.h" DESTINATION include)
''',encoding='utf-8')
    run('android-intl-configure',[CMAKE,'-S',str(wrapper),'-B',str(OUT/'android-intl'),*COMMON])
    run('android-intl-build',[CMAKE,'--build',str(OUT/'android-intl'),'--target','install','-j','4'])
    utils=OUT/'android-utils'
    run('android-utils-configure',[CMAKE,'-S',str(BASE/'fcitx5-utils-source'),'-B',str(utils),*COMMON,
        '-DCMAKE_PREFIX_PATH='+str(PREFIX),'-DECM_DIR='+str(BASE/'msys2/clang64/share/ECM/cmake'),
        '-DENABLE_X11=OFF','-DENABLE_WAYLAND=OFF','-DENABLE_DBUS=OFF','-DENABLE_SERVER=OFF',
        '-DENABLE_KEYBOARD=OFF','-DENABLE_ENCHANT=OFF','-DENABLE_EMOJI=OFF','-DENABLE_LIBUUID=OFF',
        '-DENABLE_TEST=OFF','-DENABLE_TESTING_ADDONS=OFF','-DBUILD_SPELL_DICT=OFF',
        '-DGETTEXT_MSGMERGE_EXECUTABLE='+str(BASE/'msys2/mingw32/bin/msgmerge.exe'),
        '-DGETTEXT_MSGFMT_EXECUTABLE='+str(BASE/'msys2/mingw32/bin/msgfmt.exe'),
        '-DBUILD_SHARED_LIBS=ON','-DEVENT_LOOP_BACKEND=none'])
    run('android-utils-build',[CMAKE,'--build',str(utils),'--target','Fcitx5Utils','-j','4'])
    run('android-utils-install',[CMAKE,'--install',str(utils/'src/lib/fcitx-utils')])
    archive=sources/'boost-iostreams-1.92.0.tar.gz'
    url='https://codeload.github.com/boostorg/iostreams/tar.gz/refs/tags/boost-1.92.0'
    if not archive.exists():
        with urllib.request.urlopen(url,timeout=60) as response: archive.write_bytes(response.read())
    with tarfile.open(archive) as tar:
        if not (sources/'iostreams-boost-1.92.0').exists(): tar.extractall(sources,filter='data')
    header_source=BASE/'msys2/clang64/include/boost'
    if '#define BOOST_VERSION 109200' not in (header_source/'version.hpp').read_text(encoding='utf-8'):
        raise RuntimeError('Boost headers must match pinned iostreams source 1.92.0')
    headers=PREFIX/'include/boost'
    if not (headers/'version.hpp').exists(): shutil.copytree(header_source,headers)
    manifest['boost-iostreams']={'url':url,'sha256':hashlib.sha256(archive.read_bytes()).hexdigest(),
        'headers':str(header_source),'version':'1.92.0','license':'BSL-1.0; existing MSYS2 headers plus pinned upstream source'}
    (OUT/'android-dependency-sources.json').write_text(json.dumps(manifest,indent=2),encoding='utf-8')
    wrapper=OUT/'android-boost-wrapper'; wrapper.mkdir(exist_ok=True)
    source=sources/'iostreams-boost-1.92.0'
    (wrapper/'CMakeLists.txt').write_text('''cmake_minimum_required(VERSION 3.24)
project(BoostIostreamsAndroid VERSION 1.92.0 LANGUAGES CXX)
add_library(boost_iostreams SHARED "'''+source.as_posix()+'''/src/file_descriptor.cpp" "'''+source.as_posix()+'''/src/mapped_file.cpp")
target_include_directories(boost_iostreams PRIVATE "'''+(PREFIX/'include').as_posix()+'''")
target_compile_definitions(boost_iostreams PRIVATE BOOST_IOSTREAMS_DYN_LINK BOOST_IOSTREAMS_NO_LIB)
install(TARGETS boost_iostreams LIBRARY DESTINATION lib)
''',encoding='utf-8')
    run('android-boost-configure',[CMAKE,'-S',str(wrapper),'-B',str(OUT/'android-boost'),*COMMON])
    run('android-boost-build',[CMAKE,'--build',str(OUT/'android-boost'),'--target','install','-j','4'])
    config=PREFIX/'lib/cmake/Boost-1.92.0'; config.mkdir(parents=True,exist_ok=True)
    (config/'BoostConfig.cmake').write_text('''get_filename_component(_boost_prefix "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
if(NOT TARGET Boost::boost)
  add_library(Boost::boost INTERFACE IMPORTED)
  set_target_properties(Boost::boost PROPERTIES INTERFACE_INCLUDE_DIRECTORIES "${_boost_prefix}/include")
  add_library(Boost::headers ALIAS Boost::boost)
endif()
if(NOT TARGET Boost::iostreams)
  add_library(Boost::iostreams SHARED IMPORTED)
  set_target_properties(Boost::iostreams PROPERTIES IMPORTED_LOCATION "${_boost_prefix}/lib/libboost_iostreams.so" INTERFACE_LINK_LIBRARIES Boost::boost INTERFACE_COMPILE_DEFINITIONS "BOOST_IOSTREAMS_DYN_LINK;BOOST_IOSTREAMS_NO_LIB")
endif()
set(Boost_FOUND TRUE)
set(Boost_iostreams_FOUND TRUE)
''',encoding='utf-8')
    (config/'BoostConfigVersion.cmake').write_text('''set(PACKAGE_VERSION "1.92.0")
if(PACKAGE_FIND_VERSION VERSION_GREATER PACKAGE_VERSION)
  set(PACKAGE_VERSION_COMPATIBLE FALSE)
else()
  set(PACKAGE_VERSION_COMPATIBLE TRUE)
endif()
''',encoding='utf-8')

if __name__=='__main__': main()
