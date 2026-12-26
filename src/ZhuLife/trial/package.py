from pathlib import Path
import os, subprocess as sp, zipfile, re, shutil
d=Path(__file__).resolve().parent
out=d.parent/'.artifacts/droid9'
os.chdir(out)
jdk=Path('D:/dev/Android Studio/jbr')
sdk=Path('D:/dev/android-sdk')
tools=sdk/'build-tools/35.0.0'
jar=sdk/'platforms/android-35/android.jar'
os.environ['JAVA_HOME']=str(jdk)
def run(*args):sp.run(args,check=True)
assets=Path('assets/dict')
assets.mkdir(exist_ok=True,parents=True)
for p in (out.parent/'t9-m3fycjwn/user/build').iterdir():
    if p.suffix=='.bin':shutil.copyfile(p,assets/p.name)
    elif p.suffix=='.yaml':
        lines=p.read_text('utf8').splitlines()
        (assets/p.name).write_text('\n'.join(x for x in lines if 'lua_translator@' not in x and 'simplifier@' not in x)+'\n','utf8')
run(jdk/'bin/javac.exe','-encoding','UTF-8','--release','11','-classpath',jar,'-d','classes',d/'Main.java',d/'Setup.java')
run(jdk/'bin/java.exe','-cp',tools/'lib/d8.jar','com.android.tools.r8.D8','--min-api','26','--lib',jar,'--output','.',*Path('classes').rglob('*.class'))
run(tools/'aapt2.exe','compile','--dir',d/'res','-o','resources.zip')
run(tools/'aapt2.exe','link','-I',jar,'--manifest',d/'AndroidManifest.xml','-o','manifest.apk','resources.zip')
with zipfile.ZipFile('manifest.apk') as src, zipfile.ZipFile('base.apk','w',zipfile.ZIP_DEFLATED) as dst:
    for name in src.namelist():dst.writestr(name,src.read(name),compress_type=zipfile.ZIP_STORED)
    for path in assets.iterdir():dst.write(path)
with zipfile.ZipFile('base.apk','a',zipfile.ZIP_DEFLATED) as z:
    z.write('classes.dex')
    z.write('libtrial.so','lib/arm64-v8a/libtrial.so')
run(tools/'zipalign.exe','-f','4','base.apk','aligned.apk')
apk=d.parent/'Xiaozhu-T9-keyboard-06.apk'
key=Path.home()/'.android/debug.keystore'
builder=next((Path.home()/'.gradle/caches/modules-2/files-2.1/com.android.tools.build/builder/8.13.2').glob('*/builder-8.13.2.jar'))
defaults=sp.check_output([jdk/'bin/javap.exe','-constants','-classpath',builder,
                         'com.android.builder.signing.DefaultSigningConfig'])
password=re.search(rb'DEFAULT_PASSWORD = "([^"]+)"',defaults).group(1)
signer=[jdk/'bin/java.exe','-jar',tools/'lib/apksigner.jar']
sp.run([*signer,'sign','--ks',key,'--ks-pass','stdin','--out',apk,'aligned.apk'],
       input=password+b'\n',check=True)
run(*signer,'verify','--verbose',apk)
run(tools/'zipalign.exe','-c','4',apk)
with zipfile.ZipFile(apk) as z:
    assert z.getinfo('resources.arsc').compress_type == zipfile.ZIP_STORED
    assert not z.testzip()
    for name in ['assets/dict/'+p.name for p in assets.iterdir()]+['classes.dex','lib/arm64-v8a/libtrial.so']:
        assert z.getinfo(name).file_size>0
print(apk,apk.stat().st_size)
