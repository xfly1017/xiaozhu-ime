"""Owner setup, QR pairing, and account learning sync for the Windows IME."""

from __future__ import annotations

import argparse
import base64
import ctypes
import json
import hmac
import hashlib
import os
import secrets
import socket
import subprocess
import sys
import time
import urllib.error
import urllib.request
from ctypes import wintypes
from pathlib import Path


class DataBlob(ctypes.Structure):
    _fields_ = [("size", wintypes.DWORD), ("data", ctypes.POINTER(ctypes.c_byte))]


crypt32 = ctypes.WinDLL("crypt32", use_last_error=True)
kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
crypt32.CryptProtectData.argtypes = [ctypes.POINTER(DataBlob), ctypes.c_wchar_p,
                                     ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p,
                                     wintypes.DWORD, ctypes.POINTER(DataBlob)]
crypt32.CryptUnprotectData.argtypes = [ctypes.POINTER(DataBlob), ctypes.c_void_p,
                                       ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p,
                                       wintypes.DWORD, ctypes.POINTER(DataBlob)]
kernel32.LocalFree.argtypes = [ctypes.c_void_p]


def protect(value: bytes, decrypt: bool = False) -> bytes:
    buffer = ctypes.create_string_buffer(value)
    incoming = DataBlob(len(value), ctypes.cast(buffer, ctypes.POINTER(ctypes.c_byte)))
    outgoing = DataBlob()
    function = crypt32.CryptUnprotectData if decrypt else crypt32.CryptProtectData
    arguments = (ctypes.byref(incoming), None, None, None, None, 0,
                 ctypes.byref(outgoing))
    if not function(*arguments):
        raise OSError(ctypes.get_last_error(), "Windows DPAPI failed")
    try:
        return ctypes.string_at(outgoing.data, outgoing.size)
    finally:
        kernel32.LocalFree(outgoing.data)


ROOT = Path(os.environ["APPDATA"]) / "FocusInput"
APP = Path(os.environ["LOCALAPPDATA"]) / "FocusInput" / "app"
TOKEN = ROOT / "sync-token.dat"
CONFIG = ROOT / "sync-config.json"
ACCOUNT = ROOT / "learning-account-v1.tsv"
KNOWLEDGE_KEY = ROOT / "knowledge-key.dat"
KNOWLEDGE = ROOT / "knowledge-v1.tsv"


def knowledge_key() -> bytes:
    if KNOWLEDGE_KEY.exists():
        value = protect(KNOWLEDGE_KEY.read_bytes(), decrypt=True)
    else:
        value = secrets.token_bytes(32)
        write_atomic(KNOWLEDGE_KEY, protect(value))
    if len(value) != 32:
        raise ValueError("invalid local knowledge key")
    return value


def transfer_auth_key() -> bytes:
    """Derive LAN transfer authentication key without sharing the knowledge key."""
    return hmac.new(knowledge_key(), b"focus-transfer-auth-v1", hashlib.sha256).digest()


def transfer_encryption_key() -> bytes:
    return hmac.new(knowledge_key(), b"focus-transfer-encryption-v1", hashlib.sha256).digest()


def export_knowledge_key(path: Path) -> None:
    encoded = base64.urlsafe_b64encode(knowledge_key()).rstrip(b"=") + b"\n"
    with path.open("xb") as destination:
        destination.write(encoded)
    print(f"Knowledge recovery key saved to {path}")


def import_knowledge_key(path: Path) -> None:
    encoded = path.read_bytes().strip()
    value = base64.urlsafe_b64decode(encoded + b"=" * (-len(encoded) % 4))
    if len(value) != 32:
        raise ValueError("invalid knowledge recovery key")
    if KNOWLEDGE_KEY.exists() and knowledge_key() != value:
        raise ValueError("an existing account key differs; refusing to replace it")
    write_atomic(KNOWLEDGE_KEY, protect(value))
    print("Knowledge recovery key stored with Windows DPAPI")


def config() -> dict:
    data = json.loads(CONFIG.read_text(encoding="utf-8"))
    if not isinstance(data, dict) or not data.get("server", "").startswith("https://"):
        raise ValueError("sync server must use HTTPS")
    return data


def token() -> str:
    return protect(TOKEN.read_bytes(), decrypt=True).decode("utf-8")


def refreshed_token() -> str:
    state = config()
    current = token()
    if time.time() - state.get("lastRefresh", 0) < 7 * 86400:
        return current
    _, answer = request("POST", "/ime/sync/v1/auth/refresh", current, {})
    replacement = answer["token"]
    write_atomic(TOKEN, protect(replacement.encode("utf-8")))
    state["lastRefresh"] = time.time()
    write_atomic(CONFIG, json.dumps(state, separators=(",", ":")).encode("utf-8"))
    return replacement


def request(method: str, path: str, bearer: str | None = None,
            body: dict | None = None, headers: dict | None = None):
    url = config()["server"].rstrip("/") + path
    content = None if body is None else json.dumps(body, ensure_ascii=False).encode("utf-8")
    all_headers = {"Accept": "application/json"}
    if content is not None:
        all_headers["Content-Type"] = "application/json"
    if bearer:
        all_headers["Authorization"] = "Bearer " + bearer
    if headers:
        all_headers.update(headers)
    with urllib.request.urlopen(urllib.request.Request(
            url, data=content, headers=all_headers, method=method), timeout=15) as response:
        return response.status, json.load(response)


def write_atomic(path: Path, content: bytes) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    pending = path.with_name(path.name + ".tmp")
    pending.write_bytes(content)
    pending.replace(path)


def provision(server: str) -> None:
    if not server.startswith("https://"):
        raise ValueError("sync server must use HTTPS")
    value = sys.stdin.readline().strip()
    if len(value) < 32 or len(value) > 128:
        raise ValueError("invalid account token from stdin")
    ROOT.mkdir(parents=True, exist_ok=True)
    write_atomic(TOKEN, protect(value.encode("utf-8")))
    write_atomic(CONFIG, json.dumps({"server": server.rstrip("/"),
                                    "lastRefresh": time.time()},
                                    separators=(",", ":")).encode("utf-8"))
    print("Account token stored with Windows DPAPI")


def pair() -> None:
    import qrcode

    _, data = request("POST", "/ime/sync/v1/pairings", refreshed_token())
    pair_id = data["pairId"]
    encoded_key = base64.urlsafe_b64encode(knowledge_key()).rstrip(b"=").decode("ascii")
    page = (config()["server"].rstrip("/") + "/ime/sync/pair/" + pair_id +
            "#" + data["claimSecret"] + "." + encoded_key)
    image = qrcode.make(page)
    target = ROOT / "pair-current.png"
    image.save(target)
    os.startfile(target)
    print(f"Scan the QR image at {target}; it expires in five minutes")
    deadline = time.monotonic() + min(data["expiresIn"], 300)
    while time.monotonic() < deadline:
        time.sleep(3)
        try:
            status, answer = request("GET", "/ime/sync/v1/pairings/" + pair_id,
                                     headers={"X-Ime-Pair-Secret": data["pollSecret"]})
        except urllib.error.HTTPError as error:
            if error.code == 404:
                break
            raise
        if status == 200 and answer.get("status") == "claimed":
            print("Phone paired with this account")
            target.unlink(missing_ok=True)
            return
    target.unlink(missing_ok=True)
    raise TimeoutError("pairing expired")


def _stale_transfer_service(state, now):
    clipboard = state.get('clipboard') or {}
    if state.get('confirming'):
        return False
    age = now - state.get('updatedAt', 0)
    return age > 120 or (age >= 0 and
                         (clipboard.get('listenerAlive') is False or clipboard.get('workerAlive') is False))


def _recover_stale_transfer(state, now):
    marker = ROOT / 'transfer-service-recovery.json'
    try:
        previous = json.loads(marker.read_text(encoding='utf-8'))
    except (OSError, ValueError):
        previous = {}
    stamp = state.get('updatedAt')
    pid = state.get('pid')
    if not isinstance(pid, int) or pid <= 0:
        return False
    if previous.get('pid') != pid or now - previous.get('at', now) < 60:
        if previous.get('pid') != pid:
            write_atomic(marker, json.dumps({'pid': pid, 'at': now}).encode('utf-8'))
        return False
    # Query the exact recorded process, then check image, command line and session.
    command = ("$p=Get-CimInstance Win32_Process -Filter 'ProcessId = %d'; "
               "if ($p) { $p | Select-Object ProcessId,SessionId,ExecutablePath,CommandLine | ConvertTo-Json -Compress }") % pid
    try:
        result = subprocess.run(['powershell.exe', '-NoProfile', '-NonInteractive', '-Command', command],
                                capture_output=True, text=True, timeout=10, check=True,
                                creationflags=subprocess.CREATE_NO_WINDOW)
        process = json.loads(result.stdout)
        image = Path(process['ExecutablePath']).resolve()
        allowed = (Path(os.environ.get('ProgramFiles', 'C:/Program Files')) / 'FocusInput').resolve()
        user_image = (APP / 'transfer-service' / 'focus-quick-transfer.exe').resolve()
        session = wintypes.DWORD()
        if not kernel32.ProcessIdToSessionId(os.getpid(), ctypes.byref(session)):
            return False
        if ((not image.is_relative_to(allowed) and image != user_image) or image.name.lower() != 'focus-quick-transfer.exe'
                or process['SessionId'] != session.value or '--service' not in process['CommandLine'].split()):
            return False
        # Refuse to act if the service recovered while its identity was being checked.
        current = json.loads((ROOT / 'transfer-service-state.json').read_text(encoding='utf-8'))
        if current.get('pid') != pid or not _stale_transfer_service(current, time.time()):
            marker.unlink(missing_ok=True)
            return False
        subprocess.run(['taskkill.exe', '/PID', str(pid), '/F'], capture_output=True, timeout=10, check=True,
                       creationflags=subprocess.CREATE_NO_WINDOW)
        marker.unlink(missing_ok=True)
        subprocess.Popen([str(image), '--service'], stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                         stderr=subprocess.DEVNULL, creationflags=subprocess.CREATE_NO_WINDOW)
        return True
    except (OSError, ValueError, KeyError, TypeError, subprocess.SubprocessError):
        return False


def ensure_transfer_service() -> bool:
    """Recover the configured local background receiver without opening its UI."""
    executable = APP / 'transfer-service' / 'focus-quick-transfer.exe'
    if not executable.is_file():
        executable = APP / "focus-quick-transfer.exe"
    protected = Path(os.environ.get('ProgramFiles', 'C:/Program Files')) / 'FocusInput/management/focus-quick-transfer.exe'
    if not executable.is_file() and protected.is_file():
        executable = protected
    if not executable.is_file():
        return False
    try:
        state = json.loads((ROOT / 'transfer-service-state.json').read_text(encoding='utf-8'))
        if _stale_transfer_service(state, time.time()):
            return _recover_stale_transfer(state, time.time())
        (ROOT / 'transfer-service-recovery.json').unlink(missing_ok=True)
    except (OSError, ValueError, TypeError):
        pass
    try:
        with socket.create_connection(("127.0.0.1", 18771), timeout=0.3):
            return True
    except OSError:
        pass
    kernel32.OpenMutexW.argtypes = [wintypes.DWORD, wintypes.BOOL, wintypes.LPCWSTR]
    kernel32.OpenMutexW.restype = wintypes.HANDLE
    kernel32.CloseHandle.argtypes = [wintypes.HANDLE]
    existing = kernel32.OpenMutexW(0x00100000, False, "Local\\FocusInputQuickTransferService")
    if existing:
        kernel32.CloseHandle(existing)
        return True
    try:
        subprocess.Popen([str(executable), "--service"], stdin=subprocess.DEVNULL,
                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                         creationflags=subprocess.CREATE_NO_WINDOW)
        return True
    except OSError:
        return False


def sync_rime(force: bool = False) -> None:
    if not (ROOT / 'rime-sync-enabled').is_file():
        return
    bearer = refreshed_token()
    import windows_rime_sync
    windows_rime_sync.sync(sys.modules[__name__], bearer, force=force)


def sync() -> None:
    ensure_transfer_service()
    bearer = refreshed_token()
    import mature_learning_sync
    owner = sys.modules[__name__]
    stages = (
        ("mature-learning", lambda: mature_learning_sync.sync(owner, bearer)),
        ("knowledge", lambda: sync_knowledge(bearer)),
    )
    if (ROOT / 'rime-sync-enabled').is_file():
        try:
            mature_learning_sync.installed_runtime()
        except FileNotFoundError:
            stages = tuple(stage for stage in stages if stage[0] != 'mature-learning')
        import windows_rime_sync
        stages += (('rime-learning', lambda: windows_rime_sync.sync(owner, bearer)),)
    failures = []
    first_error = None
    for name, run_stage in stages:
        try:
            run_stage()
        except Exception as error:
            detail = f"HTTP {error.code}" if isinstance(error, urllib.error.HTTPError) else type(error).__name__
            failures.append(f"{name}={detail}")
            if first_error is None:
                first_error = error
    if failures:
        raise RuntimeError("Sync incomplete: " + ", ".join(failures)) from first_error


def sync_knowledge(bearer: str) -> None:
    if not KNOWLEDGE_KEY.exists():
        return
    _, remote = request("GET", "/ime/sync/v1/knowledge", bearer)
    blob = remote.get("blob")
    if blob is None:
        return
    prefix = "focus-knowledge-v1."
    if not isinstance(blob, str) or not blob.startswith(prefix):
        raise ValueError("invalid encrypted knowledge response")
    value = blob[len(prefix):]
    sealed = base64.urlsafe_b64decode(value + "=" * (-len(value) % 4))
    from mature_learning_sync import crypto

    plain = crypto(sys.modules[__name__], "decrypt", sealed, mature=False)
    document = json.loads(plain.decode("utf-8"))
    if not isinstance(document, dict) or document.get("version") != 1 or \
            not isinstance(document.get("packs"), list) or \
            not isinstance(document.get("index"), str):
        raise ValueError("invalid knowledge document")
    index = document["index"]
    if len(index.encode("utf-8")) > 16 * 1024 * 1024:
        raise ValueError("knowledge index too large")
    for line in index.splitlines():
        parts = line.split("\t")
        if len(parts) != 2 or not parts[0] or not parts[1].isascii() or \
                not parts[1].islower() or not parts[1].isalpha():
            raise ValueError("invalid knowledge index")
    write_atomic(KNOWLEDGE, index.encode("utf-8"))


def main() -> None:
    parser = argparse.ArgumentParser()
    sub = parser.add_subparsers(dest="command", required=True)
    initial = sub.add_parser("provision")
    initial.add_argument("--server", required=True)
    sub.add_parser("pair")
    sub.add_parser("sync")
    rime = sub.add_parser("rime")
    rime.add_argument("--now", action="store_true")
    recovery = sub.add_parser("export-knowledge-key")
    recovery.add_argument("--output", type=Path, required=True)
    restore = sub.add_parser("import-knowledge-key")
    restore.add_argument("--input", type=Path, required=True)
    args = parser.parse_args()
    if args.command == "provision":
        provision(args.server)
    elif args.command == "pair":
        pair()
    elif args.command == "export-knowledge-key":
        export_knowledge_key(args.output)
    elif args.command == "import-knowledge-key":
        import_knowledge_key(args.input)
    elif args.command == "rime":
        sync_rime(force=args.now)
    else:
        sync()


if __name__ == "__main__":
    try:
        main()
        (ROOT / "sync-last-error.txt").unlink(missing_ok=True)
    except Exception as error:
        frame = error.__traceback__
        callsite = frame.tb_lineno
        while frame.tb_next is not None:
            frame = frame.tb_next
            if frame.tb_frame.f_code.co_filename == __file__:
                callsite = frame.tb_lineno
        location = f"{Path(frame.tb_frame.f_code.co_filename).name}:{frame.tb_lineno}"
        evidence = (f"location={location} callsite={callsite} root={ROOT.exists()} config={CONFIG.exists()} "
                    f"files={','.join(sorted(path.name for path in ROOT.iterdir())) if ROOT.exists() else '-'} "
                    f"app={APP}")
        write_atomic(ROOT / "sync-last-error.txt",
                     f"{type(error).__name__}: {error}\n{evidence}".encode("utf-8", errors="replace"))
        raise
