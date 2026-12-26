"""Build the same edit-graph sources for 32-bit Windows in an isolated sysroot."""
from pathlib import Path
import argparse
import os
import subprocess

parser = argparse.ArgumentParser()
parser.add_argument('--source', help='Edit-graph source tree.')
parser.add_argument('--build', help='Out-of-source build directory.')
parser.add_argument('--skip-utils', action='store_true', help='Reuse the existing x86 Fcitx SDK instead of rebuilding it.')
args = parser.parse_args()

ROOT = Path(__file__).resolve().parents[1]
BASE = ROOT/'build/mature-engine-baseline'
PREFIX = BASE/'msys2/mingw32'
SDK = BASE/'windows-sdk-x86'
CMAKE = 'D:/dev/VS2022/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe'
NINJA = 'D:/dev/VS2022/Common7/IDE/CommonExtensions/Microsoft/CMake/Ninja/ninja.exe'
env = dict(os.environ)
env['PATH'] = str(PREFIX/'bin')+';'+str(BASE/'msys2/clang64/bin')+';'+env.get('PATH', '')
env['PKG_CONFIG_PATH'] = str(PREFIX/'lib/pkgconfig')
common = ['-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release', '-DCMAKE_MAKE_PROGRAM='+NINJA,
          '-DCMAKE_C_COMPILER='+str(PREFIX/'bin/gcc.exe'),
          '-DCMAKE_CXX_COMPILER='+str(PREFIX/'bin/g++.exe'),
          '-DCMAKE_PREFIX_PATH='+str(PREFIX), '-DBUILD_SHARED_LIBS=ON',
          '-DCMAKE_CXX_FLAGS=-D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00']


def run(cmake_args, name):
    log = (Path(args.build).parent if args.build else BASE)/(name+'.log')
    log.parent.mkdir(parents=True, exist_ok=True)
    with log.open('w', encoding='utf-8') as output:
        result = subprocess.run([CMAKE, *cmake_args], env=env, stdout=output, stderr=subprocess.STDOUT)
    print(name, result.returncode, flush=True)
    if result.returncode:
        print(log.read_text(encoding='utf-8', errors='replace')[-10000:])
        raise SystemExit(result.returncode)


if not args.skip_utils:
    utils = BASE/'fcitx5-utils-x86-build'
    run(['-S', str(BASE/'fcitx5-utils-source'), '-B', str(utils), *common,
     '-DCMAKE_INSTALL_PREFIX='+str(SDK), '-DENABLE_X11=OFF', '-DENABLE_WAYLAND=OFF',
     '-DENABLE_DBUS=OFF', '-DENABLE_SERVER=OFF', '-DENABLE_KEYBOARD=OFF',
     '-DENABLE_ENCHANT=OFF', '-DENABLE_EMOJI=OFF', '-DENABLE_LIBUUID=OFF',
     '-DENABLE_TEST=OFF', '-DENABLE_TESTING_ADDONS=OFF', '-DBUILD_SPELL_DICT=OFF',
     '-DEVENT_LOOP_BACKEND=libuv'], 'x86-utils-configure')
    run(['--build', str(utils), '--target', 'Fcitx5Utils', '-j', '4'], 'x86-utils-build')
    for folder in ['src/lib/fcitx-utils']:
        run(['--install', str(utils/folder)], 'x86-utils-install')
build = Path(args.build).resolve() if args.build else BASE/'native-edit-graph-x86'
source = Path(args.source).resolve() if args.source else BASE/'libime-edit-graph'
run(['-S', str(ROOT/'tools/mature_native'), '-B', str(build), *common,
     '-DCMAKE_PREFIX_PATH='+str(PREFIX)+';'+str(SDK),
     '-DLIBIME_SOURCE_DIR='+str(source),
     '-DFM_EXPERIMENTAL_EDIT_GRAPH=ON', '-DENABLE_TEST=OFF', '-DENABLE_DATA=OFF',
     '-DENABLE_TOOLS=OFF'], 'x86-libime-configure')
run(['--build', str(build), '--target', 'mature_session_bridge', '-j', '4'], 'x86-libime-build')
