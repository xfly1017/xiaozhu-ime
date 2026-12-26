"""Bounded UI smoke test of the independent scratchpad only."""
import json
from pathlib import Path
import re
import subprocess
import uuid
import xml.etree.ElementTree as ET
from run_android_mature_probe import OUT, ADB, SERIAL

PACKAGE='co.heyin.focusime.prototype'
remote='/data/local/tmp/mature-ui-'+uuid.uuid4().hex+'.xml'

def adb(*args):
    return subprocess.check_output([ADB,'-s',SERIAL,*map(str,args)],timeout=30)

def tree():
    adb('shell','uiautomator','dump',remote)
    data=adb('exec-out','cat',remote)
    root=ET.fromstring(data)
    if not any(node.get('package')==PACKAGE for node in root.iter('node')):
        raise RuntimeError('prototype is not the visible app; no taps performed')
    return root

def tap(root,label):
    node=next((n for n in root.iter('node') if n.get('package')==PACKAGE and n.get('text')==label and n.get('clickable')=='true'),None)
    if node is None:raise RuntimeError('control not visible: '+label)
    points=list(map(int,re.findall(r'\d+',node.get('bounds'))))
    adb('shell','input','tap',str((points[0]+points[2])//2),str((points[1]+points[3])//2))

checks={}
try:
    for _ in range(8):
        root=tree()
        if any(n.get('text')=='清空组合' and n.get('enabled')=='true' for n in root.iter('node')):break
    else:raise RuntimeError('prototype did not finish initialization')
    tap(root,'清空组合')
    labels={'2':'2 ABC','3':'3 DEF','4':'4 GHI','5':'5 JKL','6':'6 MNO','7':'7 PQRS','8':'8 TUV','9':'9 WXYZ'}
    for key in '64426':tap(tree(),labels[key])
    root=tree();texts=[n.get('text','') for n in root.iter('node') if n.get('package')==PACKAGE]
    checks['nihao_preedit']='ni hao' in texts
    checks['nihao_candidate']='你好' in texts
    (OUT/'android-app-nihao.png').write_bytes(adb('exec-out','screencap','-p'))
    tap(root,'你好')
    root=tree();texts=[n.get('text','') for n in root.iter('node') if n.get('package')==PACKAGE]
    checks['candidate_commit']=any(t.endswith('你好') for t in texts) and '已就绪' in texts and 'ni hao' not in texts
    adb('shell','run-as',PACKAGE,'test','-s','files/learning/learning.snapshot')
    checks['learning_snapshot_exists']=True
    adb('shell','am','force-stop',PACKAGE)
    adb('shell','am','start','-n',PACKAGE+'/.MainActivity')
    for _ in range(8):
        root=tree()
        if any(n.get('text')=='清空组合' and n.get('enabled')=='true' for n in root.iter('node')):break
    else:raise RuntimeError('prototype did not reopen with its learning snapshot')
    checks['restart_loads_snapshot']=True
    installed=adb('shell','pm','path',PACKAGE).decode().strip().removeprefix('package:')
    installed_hash=adb('shell','sha256sum',installed).decode().split()[0]
    built=json.loads((OUT/'android-apk.json').read_text(encoding='utf-8'))
    checks['installed_apk_hash']=installed_hash==built['sha256']
    report={'checks':checks,'scope':'independent Activity only; not cross-app IME QA'}
    (OUT/'android-app-ui.json').write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8')
    print(json.dumps(report,ensure_ascii=True,indent=2))
    raise SystemExit(0 if all(checks.values()) else 1)
finally:adb('shell','rm','-f',remote)
