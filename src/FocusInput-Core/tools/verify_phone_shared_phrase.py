"""Production nine-key recall of the desktop's synthetic phrase after account sync."""
import subprocess,time,xml.etree.ElementTree as ET,json,re
from run_android_mature_probe import ADB,SERIAL,OUT
def adb(*args):return subprocess.check_output([ADB,'-s',SERIAL,*map(str,args)],timeout=30)
def text():
    adb('shell','uiautomator','dump','/data/local/tmp/shared-phrase.xml')
    root=ET.fromstring(adb('exec-out','cat','/data/local/tmp/shared-phrase.xml'))
    n=next((n for n in root.iter('node') if n.get('package')=='co.heyin.focusime' and n.get('class')=='android.widget.EditText'),None)
    if n is None:raise RuntimeError('controlled host not visible; visible packages='+','.join(sorted({n.get('package','') for n in root.iter('node')})))
    return '' if n.get('text')=='在这里试试中文、英文和常用语' else n.get('text','')
try:
    adb('shell','am','start','-f','0x04000000','-n','co.heyin.focusime/co.heyin.xiaozhu.ImeHomeActivity')
    time.sleep(1)
    baseline=text()
    root=ET.fromstring(adb('exec-out','cat','/data/local/tmp/shared-phrase.xml'))
    node=next(n for n in root.iter('node') if n.get('package')=='co.heyin.focusime' and n.get('class')=='android.widget.EditText')
    x,y,x2,y2=map(int,re.findall(r'\d+',node.get('bounds')))
    adb('shell','input','tap',(x+x2)//2,(y+y2)//2)
    adb('shell','input','keyevent','KEYCODE_MOVE_END')
    time.sleep(2)
    points={'2':(530,1705),'3':(775,1705),'4':(325,1875),'5':(530,1875),'6':(775,1875),'7':(325,2045),'8':(530,2045),'9':(775,2045)}
    if '1080x2340' not in adb('shell','wm','size').decode().replace(' ',''):raise RuntimeError('unverified layout')
    adb('shell','input','tap',950,1875)
    for key in '78494926826':adb('shell','input','tap',*points[key])
    time.sleep(1)
    if not baseline:(OUT/'shared-desktop-phrase-ninekey.png').write_bytes(adb('exec-out','screencap','-p'))
    adb('shell','input','tap',125,1570)
    actual=text()
    for _ in range(3):
        if actual==baseline+'随喜赞叹':break
        time.sleep(.3);actual=text()
    report={'checks':{'desktop-shared-phrase-ninekey-top1-commit':actual==baseline+'随喜赞叹'},'scope':'installed production IME and existing trial editor; actual encrypted account sync; preserves editor baseline'}
    (OUT/'shared-phrase-ninekey-verification.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
    print(json.dumps(report,indent=2))
    if not all(report['checks'].values()):raise SystemExit(1)
finally:adb('shell','rm','-f','/data/local/tmp/shared-phrase.xml')
