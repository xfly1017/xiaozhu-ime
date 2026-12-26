"""Build unmodified libime in an isolated Windows Clang64 environment."""
from pathlib import Path
import argparse,json,os,subprocess

parser=argparse.ArgumentParser()
parser.add_argument('--edit-graph',action='store_true')
parser.add_argument('--source',help='libime source tree. Default follows --edit-graph.')
parser.add_argument('--build',help='Out-of-source build directory. Required for an isolated rebuild.')
parser.add_argument('--skip-sdk-edit',action='store_true',help='Do not rewrite the shared Fcitx SDK CMake files.')
parser.add_argument('--cmake-source',help='Bridge CMake source. Default is tools/mature_native.')
args=parser.parse_args()

ROOT=Path(__file__).resolve().parents[1]/'build/mature-engine-baseline'
prefix=ROOT/'msys2/clang64'
sdk=ROOT/'windows-sdk'
build=Path(args.build).resolve() if args.build else ROOT/('native-edit-graph' if args.edit_graph else 'native-libime-1.1.14')
source=Path(args.source).resolve() if args.source else ROOT/('libime-edit-graph' if args.edit_graph else 'libime-1.1.14')
log_dir=build.parent if args.build else ROOT
log_prefix=build.name+'-build' if args.build else ('native-edit-build' if args.edit_graph else 'native-build')
cmake='D:/dev/VS2022/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe'
ninja='D:/dev/VS2022/Common7/IDE/CommonExtensions/Microsoft/CMake/Ninja/ninja.exe'
env=dict(os.environ)
env['PATH']=str(prefix/'bin')+';'+str(sdk/'bin')+';'+env.get('PATH','')
env['PKG_CONFIG_PATH']=str(prefix/'lib/pkgconfig')
# The official SDK embeds C:/lib/cmake; relocate only its extracted copy.
config=sdk/'lib/cmake/Fcitx5Utils/Fcitx5UtilsConfig.cmake'
original=config.read_text(encoding='utf-8')
if args.skip_sdk_edit:
    if 'C:/' in original:
        raise SystemExit('SDK still contains absolute C:/ paths; refuse to build without relocating it')
elif '"C:/lib/cmake"' in original:
    (ROOT/'Fcitx5UtilsConfig.upstream.cmake').write_text(original,encoding='utf-8')
    config.write_text(original.replace('"C:/lib/cmake"','"'+(sdk/'lib/cmake').as_posix()+'"'),encoding='utf-8')
for path in ([] if args.skip_sdk_edit else (sdk/'lib/cmake').rglob('*.cmake')):
    text=path.read_text(encoding='utf-8')
    if 'C:/' in text:
        backup=ROOT/'sdk-upstream-cmake'/path.relative_to(sdk)
        backup.parent.mkdir(parents=True,exist_ok=True)
        if not backup.exists():backup.write_text(text,encoding='utf-8')
        path.write_text(text.replace('C:/',sdk.as_posix()+'/'),encoding='utf-8')
commands=[
    [cmake,'-S',str(Path(args.cmake_source).resolve() if args.cmake_source else Path(__file__).resolve().parent/'mature_native'),'-B',str(build),'-G','Ninja',
     '-DLIBIME_SOURCE_DIR='+str(source),
     '-DFM_EXPERIMENTAL_EDIT_GRAPH='+('ON' if args.edit_graph else 'OFF'),
     '-DCMAKE_BUILD_TYPE=Release','-DCMAKE_MAKE_PROGRAM='+ninja,
     '-DCMAKE_CXX_FLAGS=-fexperimental-library',
     '-DCMAKE_C_COMPILER='+str(prefix/'bin/clang.exe'),
     '-DCMAKE_CXX_COMPILER='+str(prefix/'bin/clang++.exe'),
     '-DCMAKE_PREFIX_PATH='+str(prefix)+';'+str(sdk),
     '-DENABLE_TEST=OFF','-DENABLE_DATA=OFF','-DENABLE_TOOLS=ON',
     '-DBUILD_SHARED_LIBS=ON'],
    [cmake,'--build',str(build),'--target','mature_native_probe','mature_session_bridge','-j','4']]
log_dir.mkdir(parents=True,exist_ok=True)
(log_dir/(log_prefix+'-commands.json')).write_text(json.dumps(commands,indent=2),encoding='utf-8')
for i,command in enumerate(commands):
    with (log_dir/f'{log_prefix}-{i}.log').open('w',encoding='utf-8') as log:
        run=subprocess.run(command,env=env,stdout=log,stderr=subprocess.STDOUT)
    print('BUILD_STEP',i,'exit',run.returncode,flush=True)
    if run.returncode:
        print((log_dir/f'{log_prefix}-{i}.log').read_text(encoding='utf-8')[-10000:],flush=True)
        raise SystemExit(run.returncode)
