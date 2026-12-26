"""Build, verify, and install the shared-core TSF for the current user."""

from __future__ import annotations

import argparse
import subprocess
import sys
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
BIN = ROOT / "build-core-release" / "bin"


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("-SkipBuild", action="store_true")
    parser.add_argument("-NoExplorer", action="store_true")
    args = parser.parse_args()
    if not args.SkipBuild:
        subprocess.run([str(ROOT / "scripts" / "build_tsf_staged.bat")],
                       cwd=ROOT, check=True)
    for name in ("focus_mobile_engine_tests.exe", "focus_tests.exe",
                 "focus_tsf_com_tests.exe"):
        subprocess.run([str(BIN / name)], cwd=ROOT, check=True)
    subprocess.run([sys.executable, str(ROOT / "scripts" / "install_tsf_user.py")],
                   cwd=ROOT, check=True)
    subprocess.run([sys.executable, str(ROOT / "scripts" / "install_sync_task.py")],
                   cwd=ROOT, check=True)
    reload_command = ["powershell.exe", "-NoProfile", "-ExecutionPolicy", "Bypass",
                      "-File", str(ROOT / "scripts" / "reload_tsf.ps1")]
    if args.NoExplorer:
        reload_command.append("-NoExplorer")
    subprocess.run(reload_command, cwd=ROOT, check=True)
    print("Shared-core TSF installed for this Windows user")


if __name__ == "__main__":
    main()
