"""Obtain the single-user owner session over SSH and store it with DPAPI."""

from __future__ import annotations

import argparse
import json
import re
import subprocess
import time
from pathlib import Path

import focus_sync


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--ssh-host", required=True)
    parser.add_argument("--key", type=Path, required=True)
    parser.add_argument("--server", required=True)
    args = parser.parse_args()
    if not args.server.startswith("https://") or not args.key.is_file():
        raise ValueError("HTTPS server and existing SSH key are required")
    result = subprocess.run(
        ["ssh", "-o", "BatchMode=yes", "-o", "StrictHostKeyChecking=yes",
         "-o", "ConnectTimeout=8", "-i", str(args.key), args.ssh_host,
         "sudo docker exec focus-ime-sync python ime_sync.py bootstrap"],
        capture_output=True, text=True, check=True, timeout=30,
    )
    value = result.stdout.strip()
    if not re.fullmatch(r"[A-Za-z0-9_-]{32,128}", value):
        raise RuntimeError("server returned an invalid account token")
    focus_sync.ROOT.mkdir(parents=True, exist_ok=True)
    focus_sync.write_atomic(focus_sync.TOKEN, focus_sync.protect(value.encode("utf-8")))
    focus_sync.write_atomic(focus_sync.CONFIG, json.dumps({
        "server": args.server.rstrip("/"), "lastRefresh": time.time(),
    }, separators=(",", ":")).encode("utf-8"))
    print("Single-user account configured for this Windows user")


if __name__ == "__main__":
    try:
        main()
        focus_sync.write_atomic(focus_sync.ROOT / "bootstrap-status.txt", b"ok")
    except Exception as error:
        focus_sync.write_atomic(focus_sync.ROOT / "bootstrap-status.txt",
                                f"{type(error).__name__}: {error}".encode("utf-8", errors="replace"))
        raise
