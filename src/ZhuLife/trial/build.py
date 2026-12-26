from pathlib import Path
import subprocess as sp, re, os
d=Path(__file__).resolve().parent
b=d.parent/'.artifacts/rime-migration'
out=d.parent/'.artifacts/droid9'
out.mkdir(exist_ok=True)
os.chdir(out)
sdk=Path('D:/dev/android-sdk')
ndk=sdk/'ndk/28.2.13676358/toolchains/llvm/prebuilt/windows-x86_64/bin'
u=b/'upstream/librime'
lib=b/'sdk/android-arm64'
win=b/'build-librime-t9'
t9=b/'upstream/Xime/app/src/main/jni/librime-t9'
files=[]
for t in [win/'src/rime.dir/Release/rime.tlog/CL.command.1.tlog',win/'plugins/t9/rime-t9-objs.dir/Release/rime-t9-objs.tlog/CL.command.1.tlog']:
    files.extend(Path(x.lower()) for x in re.findall(r'[A-Z]:\\[^ \r\n|^]+\.CC\b',t.read_text('utf16')))
# MSBuild logs contain absolute paths from the machine that built librime.
def local_source(source):
    parts = source.parts
    relative = parts[parts.index('librime') + 1:]
    if relative[:2] == ('plugins', 't9'):
        return t9.joinpath(*relative[2:])
    return u.joinpath(*relative)

files=list(dict.fromkeys(local_source(p) for p in files))
print(len(files),flush=True)
assert len(files)>100 and all(p.exists() for p in files)
# Preserve the upstream checkout. The original method always returns true,
# even when the Rime dictionary rejected the write.
processor, = [p for p in files if p.name=='t9_processor.cc']
source=processor.read_text('utf8')
start=source.index('    T9_DICT_LOG(',source.index('::MemorizeEntry('))
end=source.index('\n}',start)
assert 'return true;' in source[start:end] and 'userdb_ok' in source[start:end]
patched=out/'t9_processor.cc'
patched.write_text(source[:start]+'    return userdb_ok;'+source[end:],'utf8')
files[files.index(processor)]=patched
if (d/'bridge.cc').exists(): files.append(d/'bridge.cc')
inc=' '.join('-I'+p.as_posix() for p in [lib/'include',win/'src',u/'src',u/'include',t9/'src',u/'deps/spdlog/include',b/'sdk/boost-1.92'])
cc=f'{ndk.as_posix()}/clang++.exe --target=aarch64-linux-android26 -std=c++17 -O1 -fPIC -DNDEBUG -DBOOST_DLL_USE_STD_FS -DSPDLOG_COMPILED_LIB -DRIME_EXTRA_MODULES=(t9) -DRIME_VERSION=\\"1.18.0\\" {inc}'
files.extend(p for p in (u/'deps/spdlog/src').glob('*.cpp') if p.name!='fmt.cpp')
rules=f'''rule compile
  command = {cc} -MMD -MF $out.d -c $in -o $out$extra
  depfile = $out.d
  deps = gcc
rule link
  command = {ndk.as_posix()}/clang++.exe --target=aarch64-linux-android26 -shared -static-libstdc++ -Wl,--no-undefined -Wl,-z,max-page-size=16384 -L{lib.as_posix()}/lib $in -lopencc -lleveldb -lmarisa -lyaml-cpp -llog -o $out
'''
objs=[]
for p in files:
    obj=p.name+'.o'
    assert obj not in objs
    objs.append(obj)
    rules+='build '+obj+': compile '+p.as_posix().replace(':','$:')+'\n'
    if p.name=='opencc.cc':
        rules+='  extra = $ -I'+(b/'upstream/opencc-android/src').as_posix()+'\n'
Path('build.ninja').write_text(rules+'build libtrial.so: link '+' '.join(objs)+'\n','utf8')
with open('compile.log','w',encoding='utf8') as log:
    sp.run([sdk/'cmake/3.22.1/bin/ninja.exe','-j6','-k','4'],stdout=log,stderr=sp.STDOUT,check=True)
