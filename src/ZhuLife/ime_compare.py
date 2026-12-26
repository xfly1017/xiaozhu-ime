"""Run isolated Windows-hosted NineKey probes. Neither probe exercises an APK."""
import json
import subprocess
import sys
import tempfile
from pathlib import Path

root = Path(__file__).resolve().parent
base = root / ".artifacts/rime-migration"
out = Path(tempfile.mkdtemp(prefix="compare-", dir=root / ".artifacts"))
print(out, flush=True)


def run(name, args):
    result = subprocess.run(args, cwd=out, capture_output=True, timeout=180)
    (out / (name + ".log")).write_bytes(result.stdout)
    (out / (name + ".err")).write_bytes(result.stderr)
    if result.returncode:
        print(name, result.returncode, result.stderr.decode(errors="replace")[-500:])
    return result


source = root.parent / "FocusInput-Core/tools/probe_mature_ninekey.py"
code = source.read_text(encoding="utf8")
# Preserve the original binary lookup while redirecting both report references.
if code.count("OUT/'results.json'") != 2:
    raise RuntimeError("Review upstream report paths")
code = code.replace("OUT/'results.json'", "Path('results.json')")
marker = "            check(letters+'-reading-key-alignment', all("
if code.count(marker) != 1:
    raise RuntimeError("Review upstream alignment check")
code = code.replace(marker, """            for item in values:
                if item['pinyin'].replace("'", '').translate(KEYS) != raw[:item['end']]:
                    print(letters, raw, item, file=__import__('sys').stderr)
                    break
""" + marker)
copy = out / "libime.py"
copy.write_text(f"__file__ = {str(source)!r}\n" + code, encoding="utf8")
lib = run("libime", [sys.executable, "-X", "utf8", copy, "--input", "94694664"])
if lib.stdout and (out / "results.json").exists():
    data = json.loads(lib.stdout)
    print(data["passed"], "/", data["total"], data["demo"]["candidates"][:3])

user = out / "synthetic"
user.mkdir()
(user / "default.custom.yaml").write_text(
    "patch:\n  schema_list:\n    - schema: rime_ice\n    - schema: focus_t9_ice\n",
    encoding="utf8")
ice = run("ice", [base / "probe/probe_t9_ice.exe", base / "shared-ice", user])
if not (user / "build/focus_t9_ice.schema.yaml").is_file():
    raise RuntimeError("Missing compiled T9 schema")
def inspect_ice(log):
    lines = log.decode("utf8", errors="replace").splitlines()
    pages = {row.split("\t")[1]: row.split("preedit=")[-1].replace(" ", "")
             for row in lines if row.startswith("PAGE\t") and "preedit=" in row}
    return {
        "digits": pages.get("digits") == "94694664",
        "single_found": any(row.startswith("SHORT\t") and row[6:].isdigit() for row in lines),
        "target_prefix": pages.get("after-select") == "殷94664",
        "undo_digits": pages.get("after-backspace") == "94694664",
        "completed": "DONE" in lines,
    }


checks = inspect_ice(ice.stdout)
print(checks)
if lib.returncode or ice.returncode or not all(checks.values()):
    sys.exit(1)
