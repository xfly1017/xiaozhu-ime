"""Compile a temporary dex probe and execute installed JNI without touching UI/data."""
import io,re,subprocess,zipfile
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1];OUT=ROOT/'build/android-word-probe';OUT.mkdir(exist_ok=True)
JAVA=Path(r'D:\dev\Android Studio\jbr\bin')
def run(args):
 try:return subprocess.check_output(list(map(str,args)),stderr=subprocess.STDOUT)
 except subprocess.CalledProcessError as error:
  print(error.output.decode('utf-8',errors='replace'))
  raise
def adb(*args):return run(['adb','-s','UJK0220525014607',*args])
apk=adb('shell','pm','path','co.heyin.focusime').decode().strip().split('package:')[1]
package=adb('shell','dumpsys','package','co.heyin.focusime').decode('utf-8',errors='replace')
native='/data/local/tmp/focus-word-model-probe-lib'
library_dir=OUT/'native';library_dir.mkdir(exist_ok=True)
libraries=[]
with zipfile.ZipFile(io.BytesIO(adb('exec-out','cat',apk))) as archive:
 for name in ['libzhu_ime_core.so','libc++_shared.so']:
  member='lib/arm64-v8a/'+name
  if member in archive.namelist():
   local=library_dir/name;local.write_bytes(archive.read(member));libraries.append(local)
print(run([JAVA/'javac.exe','-J-Dfile.encoding=UTF-8','-Xlint:-options','-encoding','UTF-8','--release','8','-d',OUT,ROOT/'tools/FocusWordModelProbe.java']).decode('utf-8',errors='replace'))
jar=OUT/'probe.jar'
print(run([JAVA/'java.exe','-cp',r'D:\dev\android-sdk\build-tools\35.0.0\lib\d8.jar','com.android.tools.r8.D8','--min-api','26','--output',jar,OUT/'FocusWordModelProbe.class']).decode('utf-8',errors='replace'))
remote='/data/local/tmp/focus-word-model-probe.jar'
print(adb('push',str(jar),remote).decode('utf-8',errors='replace'))
adb('shell','mkdir','-p',native)
for library in libraries:adb('push',str(library),native+'/'+library.name)
try:
 output=adb('shell','env','CLASSPATH='+remote+':'+apk,'LD_LIBRARY_PATH='+native,
    'app_process','-Djava.library.path='+native,'/system/bin','FocusWordModelProbe',apk)
 text=output.decode('utf-8',errors='replace');print(text)
 (OUT/'result.txt').write_text(text,encoding='utf-8')
finally:
 adb('shell','rm',remote)
 for library in libraries:adb('shell','rm',native+'/'+library.name)
 adb('shell','rmdir',native)
