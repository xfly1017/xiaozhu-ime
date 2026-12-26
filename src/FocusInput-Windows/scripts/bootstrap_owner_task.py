"""Run one owner bootstrap in the same interactive user context as sync tasks."""

from __future__ import annotations

import argparse
import subprocess
import sys
from datetime import datetime, timedelta
from pathlib import Path


NAME = "FocusInput Owner Bootstrap"


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--ssh-host", required=True)
    parser.add_argument("--key", type=Path, required=True)
    parser.add_argument("--server", required=True)
    args = parser.parse_args()
    pythonw = Path(sys.executable).with_name("pythonw.exe")
    script = Path(__file__).with_name("bootstrap_owner.py")
    action = (f'"{pythonw}" "{script}" --ssh-host {args.ssh_host} '
              f'--key "{args.key}" --server {args.server}')
    start = (datetime.now() + timedelta(minutes=2)).strftime("%H:%M")
    subprocess.run(["schtasks.exe", "/Create", "/SC", "ONCE", "/ST", start,
                    "/TN", NAME, "/TR", action, "/F"], check=True)
    subprocess.run(["schtasks.exe", "/Run", "/TN", NAME], check=True)
    print("Owner bootstrap launched in interactive user context")


if __name__ == "__main__":
    main()
