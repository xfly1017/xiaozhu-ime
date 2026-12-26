"""Build and exercise the same isolated prototype source on Windows x86."""
import json
import os
from pathlib import Path
import subprocess
import uuid
from evaluate_ninekey import BASE,OUT,ROOT

prefix=BASE/'msys2/mingw32';sdk=BASE/'windows-sdk-x86';build=OUT/'native-x86'
cmake='D:/dev/VS2022/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe'
ninja='D:/dev/VS2022/Common7/IDE/CommonExtensions/Microsoft/CMake/Ninja/ninja.exe'
env=dict(os.environ);env['PATH']=';'.join(map(str,[build,build/'bin',sdk/'bin',prefix/'bin',BASE/'msys2/clang64/bin']))+';'+env.get('PATH','')
env['PKG_CONFIG_PATH']=str(prefix/'lib/pkgconfig')
commands=[[cmake,'-S',str(OUT/'bridge'),'-B',str(build),'-G','Ninja',
    '-DLIBIME_SOURCE_DIR='+str(OUT/'libime'),'-DFM_EXPERIMENTAL_EDIT_GRAPH=ON',
    '-DCMAKE_BUILD_TYPE=Release','-DCMAKE_MAKE_PROGRAM='+ninja,
    '-DCMAKE_C_COMPILER='+str(prefix/'bin/gcc.exe'),'-DCMAKE_CXX_COMPILER='+str(prefix/'bin/g++.exe'),
    '-DCMAKE_PREFIX_PATH='+str(prefix)+';'+str(sdk),
    '-DENABLE_TEST=OFF','-DENABLE_DATA=OFF','-DENABLE_TOOLS=OFF','-DBUILD_SHARED_LIBS=ON'],
    [cmake,'--build',str(build),'--target','mature_ninekey_device_probe','-j','4']]
for i,command in enumerate(commands):
    with (OUT/f'x86-build-{i}.log').open('w',encoding='utf-8') as output:
        run=subprocess.run(command,env=env,stdout=output,stderr=subprocess.STDOUT)
    print('X86_BUILD',i,run.returncode,flush=True)
    if run.returncode:
        print((OUT/f'x86-build-{i}.log').read_text(encoding='utf-8')[-5000:]);raise SystemExit(run.returncode)
user=OUT/('x86-learning-'+uuid.uuid4().hex)
result=subprocess.run([str(build/'mature_ninekey_device_probe.exe'),str(BASE/'native-data/sc.dict'),str(BASE/'native-data/zh_CN.lm'),str(user)],
                      env=env,capture_output=True,text=True,encoding='utf-8',errors='replace',timeout=120)
(OUT/'x86-results.json').write_text(json.dumps({'returncode':result.returncode,'stdout':result.stdout,'stderr':result.stderr,'scope':'isolated prototype; no production DLL install'},ensure_ascii=False,indent=2),encoding='utf-8')
print(result.stdout);print(result.stderr);raise SystemExit(result.returncode)
