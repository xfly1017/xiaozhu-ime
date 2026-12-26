import hashlib
import re
import subprocess
import sys
from pathlib import Path

sys.stdout.reconfigure(encoding="utf-8")
root = Path(__file__).resolve().parents[1]
apk = root / "app/build/outputs/apk/release/app-release.apk"
local = (root / "local.properties").read_text(encoding="utf-8")
sdk = re.search(r"^sdk\.dir=(.+)$", local, re.MULTILINE)
if not sdk:
    raise SystemExit("sdk.dir missing")
sdk_root = Path(sdk.group(1).replace("\\:", ":").replace("\\\\", "\\"))
tools = sorted((sdk_root / "build-tools").glob("*/aapt.exe"), reverse=True)
if not tools:
    raise SystemExit("aapt.exe missing")
result = subprocess.run([str(tools[0]), "dump", "badging", str(apk)], capture_output=True, text=True, encoding="utf-8", check=True)
manifest = subprocess.run([str(tools[0]), "dump", "xmltree", str(apk), "AndroidManifest.xml"], capture_output=True, text=True, encoding="utf-8", check=True)
lines = [line for line in result.stdout.splitlines() if line.startswith(("package:", "application-label:", "service:"))]
for line in lines:
    print(line)
assert any("name='co.heyin.focusime'" in line for line in lines)
assert any("application-label:'专注输入法'" in line for line in lines)
assert "co.heyin.xiaozhu.ime.ZhuInputMethodService" in manifest.stdout
assert "android.permission.BIND_INPUT_METHOD" in manifest.stdout
print("bytes:", apk.stat().st_size)
print("sha256:", hashlib.sha256(apk.read_bytes()).hexdigest())
