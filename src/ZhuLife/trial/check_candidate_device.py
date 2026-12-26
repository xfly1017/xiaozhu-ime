"""Exercise the candidate only in its own trial field, then restore the prior IME."""
from pathlib import Path
import io
import subprocess
import sys
import time
import xml.etree.ElementTree as ET
from PIL import Image

adb=['D:/dev/android-sdk/platform-tools/adb.exe','-s','UJK0220525014607']
rc='co.heyin.focusime/co.heyin.xiaozhu.ime.ZhuInputMethodService'

def shell(*args):
    return subprocess.check_output(adb+['shell',*args],timeout=15).decode().strip()

def default():
    return shell('settings','get','secure','default_input_method')

def field():
    data=subprocess.check_output(adb+['exec-out','uiautomator','dump','/dev/tty'],timeout=18)
    tree=ET.fromstring(data[:data.rfind(b'</hierarchy>')+12])
    return next(x for x in tree.iter('node') if x.get('package')=='co.heyin.focusime'
                and x.get('class')=='android.widget.EditText')

if '--isolated-profile' not in sys.argv or '--learn' in sys.argv:
    raise SystemExit('Automatic learning is active. Use --isolated-profile only on a disposable test profile without pairing.')
old=default()
if '/' not in old or old==rc or rc in shell('ime','list','-s').splitlines():
    raise RuntimeError('Unexpected prior keyboard state')
if field().get('bounds')!='[60,1190][1020,1538]':
    raise RuntimeError('Unexpected test form')
try:
    shell('ime','enable',rc)
    shell('ime','set',rc)
    time.sleep(1)
    if default()!=rc or field().get('bounds')!='[60,1190][1020,1538]':
        raise RuntimeError('Candidate or test form unavailable')
    shell('input','tap','440','1300')
    time.sleep(1)
    if field().get('focused')!='true' or rc not in shell('dumpsys','input_method'):
        raise RuntimeError('Test field inactive')
    taps=[(750,1874),(324,1874),(324,1874),(538,1706),(750,1874)]
    if '--mi' in sys.argv:
        shell('; sleep 0.18; '.join(f'input tap {x} {y}' for x,y in taps+[(120,1690),(970,1570)]))
        time.sleep(.6)
        image=Image.open(io.BytesIO(subprocess.check_output(adb+['exec-out','screencap','-p'],timeout=10)))
        image.crop((0,1390,1080,2340)).resize((540,475)).save(Path('.artifacts/rime-candidate/mi.png'))
        if '--commit' in sys.argv:
            shell('input tap 468 1824; sleep 0.6; input tap 260 1690')
            time.sleep(4)
            if field().get('text')!='米好':
                raise RuntimeError('Unexpected test commit')
            print('Synthetic phrase committed',flush=True)
        sys.exit(0)
    if '--paired' in sys.argv:
        keys={'9':(750,2050),'4':(324,1874),'6':(750,1874)}
        shell('; sleep 0.18; '.join('input tap %s %s'%keys[k] for k in '94694664'))
        time.sleep(.6)
        image=Image.open(io.BytesIO(subprocess.check_output(adb+['exec-out','screencap','-p'],timeout=10)))
        image.crop((0,1450,1080,1610)).resize((540,80)).save(Path('.artifacts/rime-candidate/paired.png'))
        if field().get('focused')=='true' and default()==rc:
            shell('input tap 950 1874')
        sys.exit(0)
    for index,(x,y) in enumerate(taps):
        shell('input','tap',str(x),str(y))
        time.sleep(.35)
        frame=Image.open(io.BytesIO(subprocess.check_output(adb+['exec-out','screencap','-p'],timeout=10)))
        frame.crop((0,1450,1080,1610)).resize((540,80)).save(Path(f'.artifacts/rime-candidate/key{index}.png'))
    shell('input tap 950 1874; sleep 0.4; '+'; '.join(f'input tap {x} {y}' for x,y in taps))
    time.sleep(.6)
    image=Image.open(io.BytesIO(subprocess.check_output(adb+['exec-out','screencap','-p'],timeout=10)))
    image.crop((0,1390,1080,2340)).resize((540,475)).save(Path('.artifacts/rime-candidate/check.png'))
    if field().get('focused')!='true' or default()!=rc:
        raise RuntimeError('Candidate no longer active')
    shell('input','tap','122','1572')
    time.sleep(.35)
    if field().get('text')!='你好':
        raise RuntimeError('Unexpected committed text')
    print('Commit OK')
    shell('input tap 950 1706; sleep 0.3; input tap 950 1706')
finally:
    shell('ime','set',old)
    if default()==old:
        shell('ime','disable',rc)
    print('Restored:',default()==old and rc not in shell('ime','list','-s').splitlines())
