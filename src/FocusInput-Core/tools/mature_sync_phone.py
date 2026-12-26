"""Operate only the production IME management screen; print bounded status only."""
import argparse,re,subprocess,time,xml.etree.ElementTree as ET
from run_android_mature_probe import ADB,SERIAL,OUT
parser=argparse.ArgumentParser();parser.add_argument('action',choices=['open','sync','status','capture','delete-synthetic']);args=parser.parse_args()
def adb(*a):return subprocess.check_output([ADB,'-s',SERIAL,*map(str,a)],timeout=30)
def tree():
    adb('shell','uiautomator','dump','/data/local/tmp/mature-sync-ui.xml')
    root=ET.fromstring(adb('exec-out','cat','/data/local/tmp/mature-sync-ui.xml'))
    if not any(n.get('package')=='co.heyin.focusime' for n in root.iter('node')):raise RuntimeError('IME management screen not visible; unlock phone')
    return root
def tap(label):
    for _ in range(5):
        root=tree()
        node=next((n for n in root.iter('node') if n.get('package')=='co.heyin.focusime' and ' '.join(n.get('text','').lower().split())==' '.join(label.lower().split())),None)
        if node is not None:
            x,y,x2,y2=map(int,re.findall(r'\d+',node.get('bounds')))
            if x2>x and y2>y:adb('shell','input','tap',(x+x2)//2,(y+y2)//2);return
        scroll=next(n for n in root.iter('node') if n.get('package')=='co.heyin.focusime' and n.get('scrollable')=='true')
        x,y,x2,y2=map(int,re.findall(r'\d+',scroll.get('bounds')))
        adb('shell','input','swipe',(x+x2)//2,y+(y2-y)*4//5,(x+x2)//2,y+(y2-y)//5,400)
    raise RuntimeError('management action not found')
try:
    if args.action=='open':
        adb('shell','am','start','-n','co.heyin.focusime/co.heyin.xiaozhu.ImeHomeActivity');time.sleep(.5);tap('学习与跨设备词库管理')
    elif args.action=='sync':tap('立即同步')
    elif args.action=='delete-synthetic':
        tap('随喜赞叹  sui xi zan tan')
        tap('删除')
    elif args.action=='capture':
        root=tree()
        if not any(n.get('text','').startswith(('已学 0 个词','共享词库 0 个词')) for n in root.iter('node')):raise RuntimeError('capture restricted to empty synthetic-management state')
        (OUT/'mature-learning-management.png').write_bytes(adb('exec-out','screencap','-p'))
    for node in tree().iter('node'):
        value=node.get('text','')
        if value.startswith(('已学 ','共享词库 ','正在同步词库','同步未完成','读取失败')):print(value)
finally:adb('shell','rm','-f','/data/local/tmp/mature-sync-ui.xml')
