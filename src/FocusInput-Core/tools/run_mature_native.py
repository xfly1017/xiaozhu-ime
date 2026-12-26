"""Run native upstream session checks without a TSF/IME installation."""
from pathlib import Path
import hashlib,json,os,subprocess

ROOT=Path(__file__).resolve().parents[1]/'build/mature-engine-baseline'
build=ROOT/'native-libime-1.1.14'
out=ROOT/'native-session-run';out.mkdir(exist_ok=True)
env=dict(os.environ)
env['PATH']=';'.join(str(p) for p in [build/'bin',ROOT/'windows-sdk/bin',ROOT/'msys2/clang64/bin'])+';'+env.get('PATH','')
command=[str(build/'mature_native_probe.exe'),str(ROOT/'native-data/sc.dict'),str(ROOT/'native-data/zh_CN.lm'),
         'zhinengjiuzheng','buzhaojigaidaima','bijiaoqiang','biijaoqiang']
run=subprocess.run(command,cwd=out,env=env,capture_output=True,text=True,encoding='utf-8',errors='replace',timeout=60)
(out/'stdout.tsv').write_text(run.stdout,encoding='utf-8')
(out/'stderr.log').write_text(run.stderr,encoding='utf-8')
files=[build/'mature_native_probe.exe',build/'bin/libIMECore.dll',build/'bin/libIMEPinyin.dll']+list(out.glob('native-user.*'))
manifest={str(p):dict(bytes=p.stat().st_size,sha256=hashlib.sha256(p.read_bytes()).hexdigest()) for p in files}
(out/'manifest.json').write_text(json.dumps(dict(command=command,exit_code=run.returncode,files=manifest),indent=2),encoding='utf-8')
print('EXIT',run.returncode,run.stdout,run.stderr[-1500:],flush=True)
raise SystemExit(run.returncode)
