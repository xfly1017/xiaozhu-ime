"""Real InputConnection smoke tests; restores the user's previous IME in finally."""
import json
import re
import subprocess
import uuid
import time
import xml.etree.ElementTree as ET
from run_android_mature_probe import ADB,SERIAL,OUT
PKG='co.heyin.focusime.prototype'
IME=PKG+'/.PrototypeImeService'
REMOTE='/data/local/tmp/mature-ime-'+uuid.uuid4().hex+'.xml'
checks={};limitations=[];process_id=None
def adb(*args,check=True):
    return subprocess.run([ADB,'-s',SERIAL,*map(str,args)],capture_output=True,check=check,timeout=30).stdout
def tree():
    adb('shell','uiautomator','dump',REMOTE)
    root=ET.fromstring(adb('exec-out','cat',REMOTE))
    extra=adb('shell','dumpsys','activity','service',PKG+'/'+PKG+'.PrototypeImeService','--prototype-ui',check=False).decode('utf-8',errors='replace')
    match=re.search(r'<hierarchy>.*?</hierarchy>',extra,re.S)
    if match:root.append(ET.fromstring(match.group(0)))
    else:(OUT/'android-ime-dump-error.txt').write_text(extra,encoding='utf-8')
    if not any(n.get('package')==PKG for n in root.iter('node')):
        packages=sorted({n.get('package','') for n in root.iter('node')})
        raise RuntimeError('test app not visible; visible packages: '+','.join(packages))
    return root
def tap(label,description=False):
    root=tree();field='content-desc' if description else 'text'
    node=next((n for n in root.iter('node') if n.get('package')==PKG and n.get(field)==label and n.get('clickable')=='true'),None)
    if node is None:raise RuntimeError('control not visible: '+label)
    x1,y1,x2,y2=map(int,re.findall(r'\d+',node.get('bounds')))
    adb('shell','input','tap',(x1+x2)//2,(y1+y2)//2)
def value(root,label):return next((n.get('text','') for n in root.iter('node') if n.get('content-desc')==label),'')
def ready():
    for _ in range(8):
        root=tree()
        if any(n.get('text')=='2 ABC' and n.get('enabled')=='true' for n in root.iter('node')):return root
    own=[{k:n.get(k) for k in ['text','content-desc','enabled','bounds','class']} for n in root.iter('node') if n.get('package')==PKG]
    (OUT/'android-ime-init-nodes.json').write_text(json.dumps(own,ensure_ascii=False,indent=2),encoding='utf-8')
    (OUT/'android-ime-init.png').write_bytes(adb('exec-out','screencap','-p'))
    raise RuntimeError('IME initialization timeout')
def type_code(raw):
    labels={'2':'2 ABC','3':'3 DEF','4':'4 GHI','5':'5 JKL','6':'6 MNO','7':'7 PQRS','8':'8 TUV','9':'9 WXYZ'}
    for key in raw:tap(labels[key])
def learning_hash():
    data=adb('shell','run-as',PKG,'sha256sum','files/ime-learning/learning.snapshot',check=False).decode()
    return data.split()[0] if re.match(r'^[0-9a-f]{64}',data) else None
original=adb('shell','settings','get','secure','default_input_method').decode().strip()
enabled=adb('shell','settings','get','secure','enabled_input_methods').decode().strip()
originally_enabled=any(entry.split(';')[0]==IME for entry in enabled.split(':'))
try:
    adb('shell','am','force-stop',PKG)
    adb('shell','ime','enable',IME);adb('shell','ime','set',IME)
    adb('shell','am','start','-W','-n',PKG+'/.EditorTestActivity')
    tap('打开测试键盘')
    ready();before=learning_hash()
    tap('拒绝上屏（验证组合保留）');type_code('64426')
    root=tree();checks['host-preedit']=value(root,'测试输入框')=='ni hao'
    tap('候选 你好',True);root=tree()
    checks['rejected-commit-retains-composition']='上屏未成功' in value(root,'测试状态') and value(root,'测试预编辑')=='你好'
    checks['rejected-commit-does-not-learn']=learning_hash()==before
    tap('拒绝上屏（验证组合保留）');tap('上屏 / 重试');root=tree()
    checks['retry-commits-once']=value(root,'测试输入框')=='你好' and value(root,'测试预编辑')==''
    checks['successful-commit-saves-learning']=learning_hash() is not None
    type_code('26');root=tree();unconfirmed=value(root,'测试预编辑')
    tap('确认音节 ao',True);root=tree();checks['phonetic-ao']=value(root,'测试预编辑')=='ao'
    tap('删除 / 撤销');root=tree();checks['phonetic-undo']=value(root,'测试预编辑')==unconfirmed
    tap('确认音节 bo',True);root=tree();checks['phonetic-bo-reselection']=value(root,'测试预编辑')=='bo'
    (OUT/'android-ime.png').write_bytes(adb('exec-out','screencap','-p'))
    tap('清空组合')
    before_private=learning_hash()
    adb('shell','ime','set',original)
    adb('shell','am','force-stop',PKG)
    adb('shell','ime','set',IME)
    adb('shell','am','start','-W','-n',PKG+'/.EditorTestActivity','--ez','private','true')
    tap('打开测试键盘')
    ready();type_code('64426');tap('候选 你好',True);root=tree()
    checks['private-host-commit']=value(root,'测试输入框')=='你好'
    checks['private-host-does-not-save-learning']=learning_hash()==before_private
    checks['private-host-no-readback']=value(root,'测试回读次数')=='0'
    process_id=adb('shell','pidof',PKG,check=False).decode().strip()
    limitations.append('Password field did not expose the prototype IME on this device; system secure-input behavior prevents counting this as prototype device QA. Covered separately by policy tests.')
finally:
    adb('shell','ime','set',original,check=False)
    if not originally_enabled:adb('shell','ime','disable',IME,check=False)
    if process_id and process_id.isdigit():
        time.sleep(0.5)
        logs=adb('logcat','-d','--pid',process_id,'-s','AndroidRuntime',check=False).decode('utf-8',errors='replace')
        checks['no-prototype-crash-on-switchback']='FATAL EXCEPTION' not in logs
    restored=adb('shell','settings','get','secure','default_input_method').decode().strip()
    checks['original-ime-restored']=restored==original
    adb('shell','rm','-f',REMOTE,check=False)
    report={'checks':checks,'limitations':limitations,'original_ime':original,'scope':'separate host process controlled InputConnection; no third-party app claims'}
    (OUT/'android-ime-tests.json').write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8')
    print(json.dumps(report,ensure_ascii=True,indent=2),flush=True)
raise SystemExit(0 if all(checks.values()) else 1)
