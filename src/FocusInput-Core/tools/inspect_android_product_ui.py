"""Read the controlled host layout and capture only this test screen."""
import subprocess,xml.etree.ElementTree as ET,re,json
from run_android_mature_probe import ADB,SERIAL,OUT
def adb(*args):return subprocess.check_output([ADB,'-s',SERIAL,*map(str,args)],timeout=30)
adb('shell','uiautomator','dump','/data/local/tmp/product104.xml')
root=ET.fromstring(adb('exec-out','cat','/data/local/tmp/product104.xml'))
node=next((n for n in root.iter('node') if n.get('package')=='co.heyin.focusime.prototype' and n.get('text')=='打开测试键盘'),None)
if node is None:raise RuntimeError('controlled editor is not visible')
x,y,x2,y2=map(int,re.findall(r'\d+',node.get('bounds')))
adb('shell','input','tap',(x+x2)//2,(y+y2)//2)
(OUT/'product104.png').write_bytes(adb('exec-out','screencap','-p'))
adb('shell','rm','-f','/data/local/tmp/product104.xml')
print('captured',OUT/'product104.png')
