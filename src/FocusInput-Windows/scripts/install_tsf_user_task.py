"""Run the per-user TSF installer in the interactive Windows task context."""

from __future__ import annotations

import subprocess
import sys
from datetime import datetime, timedelta
from pathlib import Path


NAME = "FocusInput User Install"


def main() -> None:
    pythonw = Path(sys.executable).with_name("pythonw.exe")
    script = Path(__file__).with_name("install_tsf_user.py")
    action = f'"{pythonw}" "{script}"'
    start = (datetime.now() + timedelta(minutes=2)).strftime("%H:%M")
    subprocess.run(["schtasks.exe", "/Create", "/SC", "ONCE", "/ST", start,
                    "/TN", NAME, "/TR", action, "/F"], check=True)
    subprocess.run(["schtasks.exe", "/Run", "/TN", NAME], check=True)
    print("User install launched in interactive task context")


if __name__ == "__main__":
    main()
