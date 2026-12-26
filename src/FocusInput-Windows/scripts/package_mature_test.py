"""Prepare a local, separately registered x64 test package; never install it."""
from pathlib import Path
import hashlib
import json
import shutil
from prepare_mature_distribution import prepare

ROOT = Path(__file__).resolve().parents[1]
BIN = ROOT/'build-mature-tsf/bin'


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    prepare()
    version = digest(BIN/'focus_tsf.dll')[:16]
    package = ROOT/'build-mature-adapter/packages'/version
    payload = package/'payload'
    payload.mkdir(parents=True, exist_ok=True)
    for name in ('focus_tsf.dll', 'focus-register.exe', 'focus.ico',
                 'focus_tsf_host_test.exe'):
        shutil.copy2(BIN/name, payload/name)
    shutil.copytree(BIN/'resources', payload/'resources', dirs_exist_ok=True)
    scripts = package/'scripts'
    scripts.mkdir(exist_ok=True)
    shutil.copy2(ROOT/'scripts/install_mature_test.ps1', scripts)
    for name, arguments in [('install.cmd', ''), ('uninstall.cmd', ' -Remove')]:
        (package/name).write_text(
            '@echo off\r\npowershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\\install_mature_test.ps1"'
            + arguments + '\r\nif errorlevel 1 pause\r\n', encoding='ascii')
    files = [dict(path=str(p.relative_to(payload)), sha256=digest(p))
             for p in sorted(payload.rglob('*')) if p.is_file()]
    (package/'manifest.json').write_text(json.dumps(dict(version=version, arch='x64',
        clsid='{F57559A7-4565-4E70-8A30-48502FDBFCB8}', files=files), indent=2), encoding='utf-8')
    shutil.copy2(ROOT/'docs/mature-test-build-2026-11-02.md', package/'README.md')
    shutil.copytree(ROOT/'build-mature-adapter/distribution', package/'distribution', dirs_exist_ok=True)
    print('LOCAL_TEST_PACKAGE', package)
    print('FILES', len(files), 'BYTES', sum(p.stat().st_size for p in payload.rglob('*') if p.is_file()))


if __name__ == '__main__':
    main()
