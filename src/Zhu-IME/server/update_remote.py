"""Replace the Lighthouse IME sync container while retaining a stopped rollback copy."""

from __future__ import annotations

import subprocess
import time
import urllib.request
from pathlib import Path


ROOT = Path("/home/ubuntu/ime-sync")
OLD = "focus-ime-sync"
IMAGE = "focus-ime-sync:2"


def run(*args: str) -> str:
    return subprocess.run(args, check=True, capture_output=True,
                          text=True).stdout.strip()


def main() -> None:
    backup = "focus-ime-sync.rollback-" + time.strftime("%Y%m%d%H%M%S", time.gmtime())
    names = run("sudo", "docker", "ps", "-a", "--format", "{{.Names}}").splitlines()
    if OLD not in names or backup in names:
        raise RuntimeError("unexpected container state; inspect before updating")
    run("sudo", "docker", "build", "-t", IMAGE, str(ROOT / "source"))
    run("sudo", "docker", "stop", OLD)
    run("sudo", "docker", "rename", OLD, backup)
    try:
        run("sudo", "docker", "run", "-d", "--name", OLD,
            "--restart", "unless-stopped", "--memory", "256m", "--pids-limit", "64",
            "--read-only", "--tmpfs", "/tmp:rw,nosuid,size=32m",
            "-p", "127.0.0.1:8768:8768", "--env-file", str(ROOT / ".env"),
            "--mount", f"type=bind,src={ROOT / 'data'},dst=/data", IMAGE)
        for _ in range(20):
            try:
                with urllib.request.urlopen("http://127.0.0.1:8768/ime/sync/health", timeout=2) as response:
                    if response.status == 200:
                        print("Updated IME sync container is healthy")
                        return
            except Exception:
                time.sleep(1)
        raise RuntimeError("updated container health check failed")
    except Exception:
        names = run("sudo", "docker", "ps", "-a", "--format", "{{.Names}}").splitlines()
        if OLD in names:
            run("sudo", "docker", "rm", "-f", OLD)
        run("sudo", "docker", "rename", backup, OLD)
        run("sudo", "docker", "start", OLD)
        raise


if __name__ == "__main__":
    main()
