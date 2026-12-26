"""Exercise only synthetic text in the controlled separate-process editor."""
import subprocess, xml.etree.ElementTree as ET, json, time
from run_android_mature_probe import ADB, SERIAL, OUT

def adb(*args):
    return subprocess.check_output([ADB, '-s', SERIAL, *map(str,args)], timeout=30)

def host_text():
    adb('shell','uiautomator','dump','/data/local/tmp/product-learning.xml')
    root=ET.fromstring(adb('exec-out','cat','/data/local/tmp/product-learning.xml'))
    node=next((n for n in root.iter('node') if n.get('package')=='co.heyin.focusime.prototype' and n.get('content-desc')=='测试输入框'),None)
    if node is None: raise RuntimeError('controlled host is not visible')
    value=node.get('text','')
    return '' if value=='仅输入测试文字' else value

def tap(x,y): adb('shell','input','tap',x,y)
def capture(name): (OUT/name).write_bytes(adb('exec-out','screencap','-p'))
def wait_text(expected):
    for _ in range(4):
        if host_text()==expected: return True
        time.sleep(.25)
    return False
points={'2':(530,1705),'3':(775,1705),'4':(325,1875),'5':(530,1875),'6':(775,1875),'7':(325,2045),'8':(530,2045),'9':(775,2045)}
checks={}
try:
    adb('shell','am','force-stop','co.heyin.focusime.prototype')
    adb('shell','am','start','-n','co.heyin.focusime.prototype/.EditorTestActivity')
    time.sleep(3)
    if '1080x2340' not in adb('shell','wm','size').decode().replace(' ',''): raise RuntimeError('unverified screen size')
    baseline=host_text()
    tap(950,1875)  # discard the previous synthetic composition
    for iteration in range(5):
        for key in '74494664426': tap(*points[key])
        time.sleep(.25)
        tap(118,1700)  # shi
        time.sleep(.25)
        tap(118,1700)  # xiong
        time.sleep(.25)
        tap(118,2065)  # hao
        time.sleep(.25)
        if iteration==0: capture('product104-confirmed.png')
        tap(125,1570)
        checks[f'confirmed-commit-{iteration+1}']=wait_text(baseline+'师兄好'*(iteration+1))
        if not checks[f'confirmed-commit-{iteration+1}']: raise RuntimeError('synthetic commit mismatch')
    # Restart the production IME without clearing either application's data.
    adb('shell','am','force-stop','co.heyin.focusime')
    adb('shell','am','start','-n','co.heyin.focusime/co.heyin.xiaozhu.ImeHomeActivity')
    adb('shell','am','start','--activity-reorder-to-front','-n','co.heyin.focusime.prototype/.EditorTestActivity')
    tap(530,660)
    host_text()  # verify the controlled editor has returned before typing
    time.sleep(1)
    time.sleep(1)
    tap(530,660)
    time.sleep(3)
    tap(950,1875)
    for key in '74494664426': tap(*points[key])
    time.sleep(.5)
    capture('product104-learned-restart.png')
    tap(125,1570)
    checks['unconfirmed-top1-after-process-restart']=wait_text(baseline+'师兄好'*6)
    diagnostics={'baseline_length':len(baseline),'expected_length':len(baseline)+18,'actual_length':len(host_text())}
    capture('product104-learned-committed.png')
    report={'checks':checks,'lengths':diagnostics,'scope':'production APK; fresh controlled separate-process host; only synthetic training'}
    (OUT/'product104-learning-verification.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
    print(json.dumps(report,indent=2))
finally:
    adb('shell','rm','-f','/data/local/tmp/product-learning.xml')
raise SystemExit(0 if all(checks.values()) else 1)
