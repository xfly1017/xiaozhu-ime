"""Verify the installed isolated APK without touching the visible UI."""
import json
import subprocess
from run_android_mature_probe import ADB,SERIAL,OUT
package='co.heyin.focusime.prototype'
def adb(*args):return subprocess.check_output([ADB,'-s',SERIAL,*args],timeout=30).decode('utf-8').strip()
metadata=json.loads((OUT/'android-apk.json').read_text(encoding='utf-8'))
path=adb('shell','pm','path',package).removeprefix('package:')
digest=adb('shell','sha256sum',path).split()[0]
default=adb('shell','settings','get','secure','default_input_method')
report={'package':package,'sha256':digest,'matches_build':digest==metadata['sha256'],
        'default_ime':default,'prototype_is_default':default.startswith(package+'/')}
(OUT/'android-install-verified.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
print(json.dumps(report,indent=2))
raise SystemExit(0 if report['matches_build'] and not report['prototype_is_default'] else 1)
