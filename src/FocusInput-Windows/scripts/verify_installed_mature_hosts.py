"""Run the installed x64/x86 TSF hosts with fresh synthetic learning folders."""
import json,os,subprocess,uuid,winreg
from pathlib import Path
root=Path(__file__).resolve().parents[1]
work=root/'build-mature-adapter'/('installed-sync-hosts-'+uuid.uuid4().hex);work.mkdir()
keypath=r'SOFTWARE\Classes\CLSID\{7F3A1C42-9B5E-4D18-9A2F-6C8D1E4B7735}\InprocServer32'
results=[]
for arch,view in [('x64',winreg.KEY_WOW64_64KEY),('x86',winreg.KEY_WOW64_32KEY)]:
    with winreg.OpenKey(winreg.HKEY_CURRENT_USER,keypath,0,winreg.KEY_READ|view) as key:folder=Path(winreg.QueryValueEx(key,'')[0]).parent
    env=dict(os.environ);env['FOCUS_TSF_TEST_USER_DIR']=str(work/(arch+'-learning'))
    for label,arguments in [('probe',['--probe-dll']),('host',[])]:
        completed=subprocess.run([str(folder/'focus_tsf_host_test.exe'),*arguments],cwd=folder,env=env,capture_output=True,timeout=120)
        (work/(arch+'-'+label+'.log')).write_bytes(completed.stdout+completed.stderr)
        results.append({'arch':arch,'kind':label,'exit':completed.returncode})
        print(arch,label,completed.returncode,flush=True)
        if completed.returncode:print((completed.stdout+completed.stderr).decode('utf-8',errors='replace')[-1800:])
report={'results':results,'scope':'installed binaries; newly created TSF hosts; isolated synthetic learning; not WorkBuddy/ChatGPT acceptance'}
(root/'build-mature-adapter/installed-sync-hosts.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
raise SystemExit(0 if all(x['exit']==0 for x in results) else 1)
