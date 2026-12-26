"""Launch an isolated Chrome app window for the shi candidate regression."""
import json,subprocess,uuid
from pathlib import Path
root=Path(__file__).resolve().parents[1]/'build-mature-adapter'
chrome=Path('C:/Program Files/Google/Chrome/Application/chrome.exe')
if not chrome.is_file():raise FileNotFoundError('Chrome executable not found at verified installation path')
page=root/'chrome-ime-probe.html'
page.write_text('<!doctype html><meta charset="utf-8"><title>FocusInput shi regression</title><h2>FocusInput shi regression</h2><label for="editor">Type shi, then select candidate 2</label><br><textarea id="editor" aria-label="Synthetic IME test editor" style="width:95%;height:220px;font-size:28px" autofocus></textarea>',encoding='utf-8')
profile=root/('chrome-ime-profile-'+uuid.uuid4().hex)
p=subprocess.Popen([str(chrome),'--user-data-dir='+str(profile),'--no-first-run','--no-default-browser-check','--disable-background-mode','--app='+page.as_uri(),'--window-size=760,500'])
(root/'chrome-ime-probe-launch.json').write_text(json.dumps({'pid':p.pid,'profile':str(profile),'scope':'isolated synthetic browser profile; no existing browser data'}),encoding='utf-8')
print('Synthetic Chrome probe PID',p.pid)
