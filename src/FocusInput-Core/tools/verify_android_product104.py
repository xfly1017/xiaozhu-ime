"""Controlled host smoke checks against the installed production-layout arm64 IME."""
import subprocess,xml.etree.ElementTree as ET,re,json,hashlib
from run_android_mature_probe import ADB,SERIAL,OUT,ROOT
PKG='co.heyin.focusime';HOST='co.heyin.focusime.prototype'
def adb(*args):return subprocess.check_output([ADB,'-s',SERIAL,*map(str,args)],timeout=30)
def tree():
 adb('shell','uiautomator','dump','/data/local/tmp/product104.xml')
 root=ET.fromstring(adb('exec-out','cat','/data/local/tmp/product104.xml'))
 if not any(n.get('package')==HOST for n in root.iter('node')):raise RuntimeError('controlled host not visible')
 return root
def tap_text(label):
 node=next(n for n in tree().iter('node') if n.get('package')==HOST and n.get('text')==label and n.get('clickable')=='true')
 x,y,x2,y2=map(int,re.findall(r'\d+',node.get('bounds')));adb('shell','input','tap',(x+x2)//2,(y+y2)//2)
def host_text():return next(n.get('text','') for n in tree().iter('node') if n.get('content-desc')=='测试输入框')
def type_code(raw):
 # Bounds from inspected 1080x2340 production-layout screenshots; never used outside this host.
 if '1080x2340' not in adb('shell','wm','size').decode().replace(' ',''):raise RuntimeError('unverified screen size')
 points={'2':(530,1705),'3':(775,1705),'4':(325,1875),'5':(530,1875),'6':(775,1875),'7':(325,2045),'8':(530,2045),'9':(775,2045)}
 for key in raw:adb('shell','input','tap',*points[key])
def capture(name):(OUT/name).write_bytes(adb('exec-out','screencap','-p'))
checks={}
try:
 baseline=host_text()
 tap_text('拒绝上屏（验证组合保留）');type_code('64426')
 capture('product104-reject-before.png')
 adb('shell','input','tap',125,1570)
 checks['rejected-host-text-unchanged']=host_text()==baseline
 capture('product104-rejected.png')
 tap_text('拒绝上屏（验证组合保留）')
 adb('shell','input','tap',125,1570)
 checks['retry-commit-once']=host_text()==baseline+'你好'
 type_code('74494664426');capture('product104-long.png')
 apk=ROOT.parent/'Zhu-IME/app/build/outputs/apk/release/app-release.apk'
 path=adb('shell','pm','path',PKG).decode().strip().removeprefix('package:')
 digest=adb('shell','sha256sum',path).decode().split()[0]
 checks['installed-release-hash']=digest==hashlib.sha256(apk.read_bytes()).hexdigest()
 report={'checks':checks,'apk_sha256':digest,'scope':'production layout in controlled separate process host; screenshots require inspection'}
 (OUT/'product104-verification.json').write_text(json.dumps(report,indent=2),encoding='utf-8');print(json.dumps(report,indent=2))
finally:adb('shell','rm','-f','/data/local/tmp/product104.xml')
raise SystemExit(0 if all(checks.values()) else 1)
