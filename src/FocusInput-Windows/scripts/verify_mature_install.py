"""Read-only verification of the independently installed mature test build."""
import hashlib
import json
import os
from pathlib import Path
import sys
import winreg


def registration(root, clsid, view):
    with winreg.OpenKey(root, 'SOFTWARE\\Classes\\CLSID\\'+clsid+'\\InprocServer32',
                        0, winreg.KEY_READ | view) as key:
        return winreg.QueryValueEx(key, '')[0]


def main():
    package = Path(sys.argv[1])
    manifest = json.loads((package/'manifest.json').read_text(encoding='utf-8'))
    target = Path(os.environ['ProgramFiles'])/'FocusInput-MatureTest'/manifest['version']
    for entry in manifest['files']:
        path = target/entry['path']
        if hashlib.sha256(path.read_bytes()).hexdigest() != entry['sha256']:
            raise RuntimeError('Installed file mismatch: '+str(path))
    result = dict(version=manifest['version'], verified_files=len(manifest['files']),
                  test_registrations={}, production_registrations={})
    original = '{7F3A1C42-9B5E-4D18-9A2F-6C8D1E4B7735}'
    for name, root in [('HKLM', winreg.HKEY_LOCAL_MACHINE), ('HKCU', winreg.HKEY_CURRENT_USER)]:
        path = registration(root, manifest['clsid'], winreg.KEY_WOW64_64KEY)
        if Path(path) != target/'focus_tsf.dll':
            raise RuntimeError('Test COM path mismatch: '+path)
        result['test_registrations'][name] = path
        for arch, view, expected in [
            ('x64', winreg.KEY_WOW64_64KEY, Path(os.environ['ProgramFiles'])/'FocusInput/focus_tsf.20261101172252.779eb64f.dll'),
            ('x86', winreg.KEY_WOW64_32KEY, Path(os.environ['ProgramFiles'])/'FocusInput/x86/49809c2586aede8d/focus_tsf.dll'),
        ]:
            original_path = registration(root, original, view)
            if Path(original_path) != expected:
                raise RuntimeError('Production registration differs from prior runtime: '+original_path)
            result['production_registrations'][name+'-'+arch] = original_path
    host_log = (package/'host-test.log').read_text(encoding='utf-8-sig')
    if 'ALL PASS' not in host_log or '失败项=0' not in host_log:
        raise RuntimeError('Real host acceptance did not pass')
    result['host_test'] = 'ALL PASS'
    (package/'installed-verification.json').write_text(json.dumps(result, indent=2), encoding='utf-8')
    print(json.dumps(result, indent=2))


if __name__ == '__main__':
    main()
