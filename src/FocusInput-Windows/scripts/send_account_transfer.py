"""Send an encrypted file to a same-account LAN receiver (first client slice)."""

from __future__ import annotations

import argparse
import base64
import hashlib
import hmac
import secrets
import socket
import struct
from pathlib import Path

from cryptography.hazmat.primitives.ciphers.aead import AESGCM

from focus_sync import config, transfer_auth_key, transfer_encryption_key
from send_to_xiaozhu import MAX_BYTES, read_utf, write_utf


def encoded(data: bytes) -> str:
    return base64.urlsafe_b64encode(data).rstrip(b"=").decode("ascii")


def send_file(host: str, source: Path, port: int = 18765) -> str:
    if not source.is_file():
        raise ValueError("select a file")
    if not 1 <= len(source.name) <= 200 or any(ord(ch) < 32 for ch in source.name):
        raise ValueError("invalid file name")
    size = source.stat().st_size
    if not 1 <= size <= MAX_BYTES:
        raise ValueError("file size is outside receiver limits")
    device_id = config().get("deviceId")
    if not isinstance(device_id, str) or not 16 <= len(device_id) <= 80 or \
            not all(ch.isascii() and (ch.isalnum() or ch in "_-") for ch in device_id):
        raise ValueError("run focus_sync.py sync once to assign this device an ID")
    digest = hashlib.sha256()
    with source.open("rb") as file:
        for block in iter(lambda: file.read(1024 * 1024), b""):
            digest.update(block)
    checksum = digest.hexdigest()
    nonce = secrets.token_bytes(8)
    nonce_text = encoded(nonce)
    header = f"focus-transfer-v1\n{device_id}\n{source.name}\n{size}\n{checksum}\n{nonce_text}".encode("utf-8")
    proof = encoded(hmac.digest(transfer_auth_key(), header, "sha256"))
    cipher = AESGCM(transfer_encryption_key())
    with socket.create_connection((host, port), timeout=10) as sock:
        sock.settimeout(60)
        write_utf(sock, "FOCUS-TRANSFER-1")
        write_utf(sock, device_id)
        write_utf(sock, source.name)
        sock.sendall(struct.pack(">q", size))
        write_utf(sock, checksum)
        write_utf(sock, nonce_text)
        write_utf(sock, proof)
        ready = read_utf(sock)
        if ready != "READY":
            raise RuntimeError(ready)
        with source.open("rb") as file:
            for index, block in enumerate(iter(lambda: file.read(64 * 1024), b"")):
                counter = struct.pack(">I", index)
                sock.sendall(cipher.encrypt(nonce + counter, block, header + counter))
        response = read_utf(sock)
    expected_receipt = encoded(hmac.digest(transfer_auth_key(),
        f"OK\n{nonce_text}\n{checksum}".encode("utf-8"), "sha256"))
    if not response.startswith("OK:") or not hmac.compare_digest(response[3:], expected_receipt):
        raise RuntimeError("receiver did not confirm an authenticated file save")
    return checksum


def main() -> None:
    parser = argparse.ArgumentParser(description="Send a file to linked Xiaozhu on the same LAN")
    parser.add_argument("host", help="target phone's LAN IPv4 address")
    parser.add_argument("file", type=Path)
    args = parser.parse_args()
    checksum = send_file(args.host, args.file)
    print(f"Transfer complete: {args.file.name}; SHA-256 {checksum}")


if __name__ == "__main__":
    main()
