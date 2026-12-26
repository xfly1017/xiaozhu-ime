"""Run account learning sync every five minutes for the current Windows user."""

from __future__ import annotations

import subprocess
import sys
from pathlib import Path


NAME = "FocusInput Learning Sync"


def main() -> None:
    pythonw = Path(sys.executable).with_name("pythonw.exe")
    script = Path(__file__).with_name("focus_sync.py")
    if not pythonw.is_file() or not script.is_file():
        raise FileNotFoundError("Python GUI runtime or sync script is missing")
    action = f'"{pythonw}" "{script}" sync'
    subprocess.run(["schtasks.exe", "/Create", "/SC", "MINUTE", "/MO", "5",
                    "/TN", NAME, "/TR", action, "/F"], check=True)
    subprocess.run(["schtasks.exe", "/Run", "/TN", NAME], check=True)
    print("Windows learning sync task created and started")


if __name__ == "__main__":
    main()
