"""Account-authenticated, chunk-encrypted LAN receiver for the Windows page."""

from __future__ import annotations

import base64
import hashlib
import hmac
import os
import re
import socket
import struct
import tempfile
from pathlib import Path

from cryptography.hazmat.primitives.ciphers.aead import AESGCM

from focus_sync import ROOT, transfer_auth_key, transfer_encryption_key
from send_to_xiaozhu import read_exact, read_utf, write_utf


MAX_BYTES = 2 * 1024 * 1024 * 1024
CHUNK = 64 * 1024
DEVICE_RE = re.compile(r"^[A-Za-z0-9_-]{16,80}$")


def received_folder() -> Path:
    folder = ROOT / "received-files"
    folder.mkdir(parents=True, exist_ok=True)
    return folder


def safe_name(name: str) -> bool:
    return 1 <= len(name) <= 200 and name not in (".", "..") and not any(
        ord(ch) < 32 or ch in '<>:"/\\|?*' for ch in name
    ) and not name.endswith((" ", "."))


def available_name(folder: Path, name: str) -> Path:
    stem = Path(name).stem
    extension = Path(name).suffix
    target = folder / name
    for suffix in range(1, 1000):
        if not target.exists():
            return target
        target = folder / f"{stem} ({suffix}){extension}"
    raise FileExistsError("too many files with the same name")


def decode(value: str) -> bytes:
    return base64.urlsafe_b64decode(value + "=" * (-len(value) % 4))


def encode(value: bytes) -> str:
    return base64.urlsafe_b64encode(value).rstrip(b"=").decode("ascii")


def receive_file(conn: socket.socket, folder: Path | None = None,
                 auth_key: bytes | None = None, encryption_key: bytes | None = None,
                 confirm=None) -> Path:
    conn.settimeout(60)
    folder = folder or received_folder()
    auth_key = auth_key or transfer_auth_key()
    encryption_key = encryption_key or transfer_encryption_key()
    if read_utf(conn) != "FOCUS-TRANSFER-1":
        raise ValueError("unsupported transfer protocol")
    device = read_utf(conn)
    name = read_utf(conn)
    size = struct.unpack(">q", read_exact(conn, 8))[0]
    checksum = read_utf(conn)
    nonce_text = read_utf(conn)
    proof_text = read_utf(conn)
    if not DEVICE_RE.fullmatch(device) or not safe_name(name) or not 1 <= size <= MAX_BYTES or \
            not re.fullmatch(r"[0-9a-f]{64}", checksum) or \
            not re.fullmatch(r"[A-Za-z0-9_-]{11}", nonce_text) or \
            not re.fullmatch(r"[A-Za-z0-9_-]{43}", proof_text):
        raise ValueError("invalid transfer header")
    nonce = decode(nonce_text)
    proof = decode(proof_text)
    if len(nonce) != 8 or len(proof) != 32:
        raise ValueError("invalid transfer authentication")
    header = f"focus-transfer-v1\n{device}\n{name}\n{size}\n{checksum}\n{nonce_text}".encode("utf-8")
    if not hmac.compare_digest(proof, hmac.digest(auth_key, header, "sha256")):
        raise ValueError("unlinked transfer device")
    if confirm is not None and not confirm(device, name, size):
        write_utf(conn, "REJECTED")
        raise PermissionError("receiver declined the file")
    write_utf(conn, "READY")
    cipher = AESGCM(encryption_key)
    folder.mkdir(parents=True, exist_ok=True)
    fd, temporary = tempfile.mkstemp(prefix="incoming-", suffix=".part", dir=folder)
    try:
        digest = hashlib.sha256()
        with os.fdopen(fd, "wb") as output:
            remaining = size
            index = 0
            while remaining:
                length = min(CHUNK, remaining)
                counter = struct.pack(">I", index)
                sealed = read_exact(conn, length + 16)
                plain = cipher.decrypt(nonce + counter, sealed, header + counter)
                if len(plain) != length:
                    raise ValueError("invalid transfer chunk")
                output.write(plain)
                digest.update(plain)
                remaining -= length
                index += 1
        if digest.hexdigest() != checksum:
            raise ValueError("file checksum mismatch")
        destination = available_name(folder, name)
        os.rename(temporary, destination)
        receipt = encode(hmac.digest(auth_key,
            f"OK\n{nonce_text}\n{checksum}".encode("utf-8"), "sha256"))
        write_utf(conn, "OK:" + receipt)
        return destination
    finally:
        if os.path.exists(temporary):
            os.unlink(temporary)
