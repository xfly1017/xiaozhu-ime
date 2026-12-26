"""Deploy the isolated IME sync service on the existing Lighthouse host."""

from __future__ import annotations

import os
import secrets
import subprocess
import time
import urllib.request
from pathlib import Path


ROOT = Path("/home/ubuntu/ime-sync")
SOURCE = ROOT / "source"
DATA = ROOT / "data"
ENV = ROOT / ".env"
CADDY = Path("/home/ubuntu/satellite/Caddyfile")
IMAGE = "focus-ime-sync:1"
CONTAINER = "focus-ime-sync"


def run(*args: str) -> str:
    result = subprocess.run(args, check=True, capture_output=True, text=True)
    return result.stdout.strip()


def write_caddy(content: str) -> None:
    # This file is a single-file Docker bind mount; preserve its inode.
    with CADDY.open("r+", encoding="utf-8") as target:
        target.seek(0)
        target.write(content)
        target.truncate()


def main() -> None:
    if not all((SOURCE / name).is_file() for name in
               ("Dockerfile", "requirements.txt", "ime_sync.py", "sms_tencent.py")):
        raise RuntimeError("deployment source incomplete")
    DATA.mkdir(parents=True, exist_ok=True)
    run("sudo", "chown", "65532:65532", str(DATA))
    if not ENV.exists():
        descriptor = os.open(ENV, os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o600)
        with os.fdopen(descriptor, "w", encoding="ascii") as secret_file:
            secret_file.write("IME_SYNC_SECRET=" + secrets.token_hex(32) + "\n")
            secret_file.write("IME_SYNC_AUTH_MODE=single-user\n")
            secret_file.write("IME_SYNC_DATABASE=/data/ime-sync.sqlite\n")
    names = run("sudo", "docker", "ps", "-a", "--format", "{{.Names}}").splitlines()
    if CONTAINER in names:
        raise RuntimeError("sync container already exists; inspect before replacing")
    print("Building isolated IME sync image")
    run("sudo", "docker", "build", "-t", IMAGE, str(SOURCE))
    print("Starting isolated IME sync container")
    run("sudo", "docker", "run", "-d", "--name", CONTAINER,
        "--restart", "unless-stopped", "--memory", "256m", "--pids-limit", "64",
        "--read-only", "--tmpfs", "/tmp:rw,nosuid,size=32m",
        "-p", "127.0.0.1:8768:8768", "--env-file", str(ENV),
        "--mount", f"type=bind,src={DATA},dst=/data", IMAGE)
    for _ in range(20):
        try:
            with urllib.request.urlopen("http://127.0.0.1:8768/ime/sync/health", timeout=2) as response:
                if response.status == 200:
                    break
        except Exception:
            time.sleep(1)
    else:
        run("sudo", "docker", "rm", "-f", CONTAINER)
        raise RuntimeError("sync container failed its local health check")

    previous = CADDY.read_text(encoding="utf-8")
    if "handle /ime/sync/*" not in previous:
        marker = "    reverse_proxy 127.0.0.1:9000 {"
        if previous.count(marker) != 1:
            raise RuntimeError("Caddy fallback route changed; inspect manually")
        route = "    handle /ime/sync/* {\n        reverse_proxy 127.0.0.1:8768\n    }\n\n"
        updated = previous.replace(marker, route + marker, 1)
        (ROOT / "Caddyfile.previous").write_text(previous, encoding="utf-8")
        write_caddy(updated)
        try:
            run("sudo", "docker", "exec", "satellite-caddy", "caddy", "validate",
                "--config", "/etc/caddy/Caddyfile")
            run("sudo", "docker", "exec", "satellite-caddy", "caddy", "reload",
                "--config", "/etc/caddy/Caddyfile")
        except Exception:
            write_caddy(previous)
            run("sudo", "docker", "exec", "satellite-caddy", "caddy", "reload",
                "--config", "/etc/caddy/Caddyfile")
            raise
    elif "reverse_proxy 127.0.0.1:8768" not in previous:
        raise RuntimeError("sync route points to a different target")
    print("IME sync service and Caddy route are healthy")


if __name__ == "__main__":
    main()
