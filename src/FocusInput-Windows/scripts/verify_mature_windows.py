"""Verify the isolated Windows build without changing system registration."""
from pathlib import Path
import shutil
import subprocess
import uuid

ROOT = Path(__file__).resolve().parents[1]
BIN = ROOT/'build-mature-tsf/bin'
WORK = ROOT/'build-mature-adapter'


def main():
    parser = subprocess.run(['powershell.exe', '-NoProfile', '-Command',
        "$issues = $null; [System.Management.Automation.Language.Parser]::ParseFile('"
        + str(ROOT/'scripts/install_mature_test.ps1')
        + "', [ref]$null, [ref]$issues) | Out-Null; $issues | ForEach-Object { Write-Output $_.Message }; if ($issues.Count) { exit 1 }"],
        capture_output=True, timeout=20)
    if parser.returncode:
        raise RuntimeError(parser.stdout.decode('utf-8', errors='replace') + parser.stderr.decode('utf-8', errors='replace'))
    print('INSTALLER_SYNTAX_PASS')
    for name in ('runtime', 'assets'):
        shutil.copytree(WORK/'stage'/name, BIN/'resources/share/mature'/name,
                        dirs_exist_ok=True)
    user = WORK/('verify-'+uuid.uuid4().hex)
    user.mkdir()
    commands = [
        ['focus_tests.exe'],
        ['focus_mobile_engine_tests.exe'],
        ['focus_tsf_com_tests.exe'],
        ['focus_mature_engine_tests.exe', str(BIN/'resources/share'), str(user)],
    ]
    failures = 0
    for args in commands:
        log = WORK/(args[0]+'.log')
        with log.open('w', encoding='utf-8') as output:
            result = subprocess.run([str(BIN/args[0]), *args[1:]], cwd=BIN,
                                    stdout=output, stderr=subprocess.STDOUT,
                                    timeout=120)
        print(args[0], 'EXIT', result.returncode)
        print(log.read_text(encoding='utf-8', errors='replace')[-1600:])
        failures += result.returncode != 0
    raise SystemExit(bool(failures))


if __name__ == '__main__':
    main()
