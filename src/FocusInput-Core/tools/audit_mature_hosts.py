"""Read-only activation registration audit, no product or user-data changes."""
import json
from pathlib import Path
import winreg

clsid = '{7F3A1C42-9B5E-4D18-9A2F-6C8D1E4B7735}'
rows = []
for root_name, root in [('HKCU', winreg.HKEY_CURRENT_USER), ('HKLM', winreg.HKEY_LOCAL_MACHINE)]:
    for bits, view in [(64, winreg.KEY_WOW64_64KEY), (32, winreg.KEY_WOW64_32KEY)]:
        path = 'Software\\Classes\\CLSID\\' + clsid + '\\InprocServer32'
        try:
            with winreg.OpenKey(root, path, 0, winreg.KEY_READ | view) as key:
                value = winreg.QueryValueEx(key, '')[0]
            rows.append({'root':root_name,'bits':bits,'path':value,'exists':Path(value).is_file()})
        except OSError as exc:
            rows.append({'root':root_name,'bits':bits,'error':str(exc)})
out = Path(__file__).resolve().parents[1]/'build/mature-engine-baseline/ninekey-prototype/host-registration.json'
out.write_text(json.dumps(rows,ensure_ascii=False,indent=2),encoding='utf-8')
print(json.dumps(rows,ensure_ascii=True,indent=2))
