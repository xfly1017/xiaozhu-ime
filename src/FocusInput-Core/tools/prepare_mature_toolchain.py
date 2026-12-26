"""Prepare an isolated MSYS2 Clang64 sysroot from checksum-verified packages."""
from pathlib import Path
import hashlib,io,json,re,shutil,sys,tarfile,urllib.request

ROOT=Path(__file__).resolve().parents[1]/'build/mature-engine-baseline'
sys.path.insert(0,str(ROOT/'python-deps'))
import zstandard
X86 = '--x86' in sys.argv
FLAVOR = 'mingw32' if X86 else 'clang64'
BASE='https://repo.msys2.org/mingw/' + FLAVOR + '/'
cache=ROOT/'packages';cache.mkdir(exist_ok=True)
sysroot=ROOT/'msys2';sysroot.mkdir(exist_ok=True)
database=ROOT/(FLAVOR + '.db')
if not database.exists():database.write_bytes(urllib.request.urlopen(BASE+FLAVOR+'.db',timeout=30).read())
data=database.read_bytes()
if data.startswith(b'\x28\xb5\x2f\xfd'):
    data=zstandard.ZstdDecompressor().stream_reader(io.BytesIO(data)).read()
packages={}
with tarfile.open(fileobj=io.BytesIO(data)) as archive:
    for m in archive:
        if m.name.endswith('/desc'):
            text=archive.extractfile(m).read().decode()
            desc={b.splitlines()[0].strip('%'):b.splitlines()[1:] for b in text.split('\n\n') if b.strip()}
            packages[desc['NAME'][0]]=desc
providers={re.split('[<>=]',p)[0]:name for name,d in packages.items() for p in d.get('PROVIDES',[])}
todo=[('mingw-w64-i686-' if X86 else 'mingw-w64-clang-x86_64-')+n for n in [('gcc' if X86 else 'clang'),'boost','zstd','extra-cmake-modules','pkgconf','libuv','dlfcn','gettext-runtime']]
if X86:
    todo.append('mingw-w64-i686-gettext-tools')
archive_index = None

def archived_package(name):
    global archive_index
    if archive_index is None:
        archive_index = urllib.request.urlopen(BASE, timeout=30).read().decode('utf-8')
    candidates = re.findall(r'href="(' + re.escape(name) + r'-[0-9][^"]*\.pkg\.tar\.zst)"', archive_index)
    candidates = [x for x in candidates if re.match(re.escape(name) + r'-[0-9]', x)]
    if not candidates:
        raise RuntimeError('No official archived package: ' + name)
    filename = candidates[-1]
    target = cache/filename
    if not target.exists():
        target.write_bytes(urllib.request.urlopen(BASE+filename, timeout=60).read())
    with zstandard.ZstdDecompressor().stream_reader(target.open('rb')) as stream:
        with tarfile.open(fileobj=stream, mode='r|') as archive:
            for member in archive:
                if member.name == '.PKGINFO':
                    info = archive.extractfile(member).read().decode('utf-8')
                    break
            else:
                raise RuntimeError('Missing package metadata: ' + filename)
    return {'NAME':[name], 'FILENAME':[filename], 'CSIZE':[str(target.stat().st_size)],
            'SHA256SUM':[hashlib.sha256(target.read_bytes()).hexdigest()],
            'DEPENDS':re.findall(r'^depend = (.+)$', info, re.M),
            'PROVENANCE':['official HTTPS archive; local digest, absent from current database']}
selected=set()
while todo:
    name=todo.pop()
    if name not in packages:name=providers.get(name,name)
    if name in selected:continue
    if name not in packages:
        if not X86:raise RuntimeError('Unresolved dependency: '+name)
        packages[name] = archived_package(name)
    selected.add(name)
    todo.extend(re.split('[<>=]',d)[0] for d in packages[name].get('DEPENDS',[]))
manifest=[packages[n] for n in sorted(selected)]
(ROOT/('toolchain-packages-x86.json' if X86 else 'toolchain-packages.json')).write_text(json.dumps(manifest,indent=2),encoding='utf-8')
print('PLAN',len(manifest),'packages',round(sum(int(d['CSIZE'][0]) for d in manifest)/1e6,1),'MB',flush=True)
if '--plan' in sys.argv:raise SystemExit(0)
links=[]
for desc in manifest:
    name=desc['FILENAME'][0];target=cache/name
    expected=desc['SHA256SUM'][0]
    if not target.exists() or hashlib.sha256(target.read_bytes()).hexdigest()!=expected:
        with urllib.request.urlopen(BASE+name,timeout=45) as response, target.with_suffix('.partial').open('wb') as output:
            shutil.copyfileobj(response,output)
        assert hashlib.sha256(target.with_suffix('.partial').read_bytes()).hexdigest()==expected,name
        target.with_suffix('.partial').replace(target)
    marker=cache/(name+'.extracted')
    if marker.exists():continue
    with zstandard.ZstdDecompressor().stream_reader(target.open('rb')) as stream:
        with tarfile.open(fileobj=stream,mode='r|') as archive:
            for member in archive:
                if not member.name.startswith(FLAVOR + '/'):continue
                path=(sysroot/member.name).resolve()
                assert path.is_relative_to(sysroot.resolve()),member.name
                if member.isdir():path.mkdir(parents=True,exist_ok=True)
                elif member.isfile():
                    path.parent.mkdir(parents=True,exist_ok=True)
                    with archive.extractfile(member) as src,path.open('wb') as dst:shutil.copyfileobj(src,dst)
                elif member.issym() or member.islnk():
                    source=(sysroot/member.linkname if member.islnk() or member.linkname.startswith(FLAVOR + '/') else path.parent/member.linkname).resolve()
                    assert source.is_relative_to(sysroot.resolve())
                    links.append((path,source))
    marker.write_text(expected,encoding='ascii')
    print('READY',name,flush=True)
for _ in range(3):
    for path,source in links:
        if source.is_file() and not path.exists():shutil.copy2(source,path)
print('TOOLCHAIN_READY',sysroot/FLAVOR,flush=True)
