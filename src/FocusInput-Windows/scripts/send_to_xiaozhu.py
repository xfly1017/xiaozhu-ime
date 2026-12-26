"""Send one media file to the current Xiaozhu receiver for LAN smoke testing.

The receiver's ZHU-SAT-1 protocol is temporary. This tool is not the final
account-linked quick-transfer client.
"""

from __future__ import annotations

import argparse
import hashlib
import socket
import struct
from pathlib import Path


EXTENSIONS = {"mp3", "m4a", "aac", "wav", "ogg", "flac", "mp4", "mkv", "webm"}
MAX_BYTES = 2 * 1024 * 1024 * 1024


def write_utf(sock: socket.socket, value: str) -> None:
    # Java DataOutputStream.writeUTF uses modified UTF-8. Non-BMP characters
    # are encoded as two UTF-16 surrogate code units.
    encoded = bytearray()
    units = value.encode("utf-16-be", "surrogatepass")
    for index in range(0, len(units), 2):
        code = (units[index] << 8) | units[index + 1]
        if 1 <= code <= 0x7F:
            encoded.append(code)
        elif code <= 0x7FF:
            encoded.extend((0xC0 | (code >> 6), 0x80 | (code & 0x3F)))
        else:
            encoded.extend((0xE0 | (code >> 12), 0x80 | ((code >> 6) & 0x3F),
                            0x80 | (code & 0x3F)))
    if len(encoded) > 65535:
        raise ValueError("field exceeds Java UTF limit")
    sock.sendall(struct.pack(">H", len(encoded)) + encoded)


def read_utf(sock: socket.socket) -> str:
    length = struct.unpack(">H", read_exact(sock, 2))[0]
    return read_exact(sock, length).decode("utf-8")


def read_exact(sock: socket.socket, size: int) -> bytes:
    chunks = bytearray()
    while len(chunks) < size:
        part = sock.recv(size - len(chunks))
        if not part:
            raise ConnectionError("receiver closed the connection")
        chunks.extend(part)
    return bytes(chunks)


def send_file(host: str, pin: str, source: Path, port: int = 18765) -> str:
    if not pin.isascii() or not pin.isdecimal() or len(pin) != 6:
        raise ValueError("receiver PIN must have six digits")
    if not source.is_file() or source.suffix.lower().lstrip(".") not in EXTENSIONS:
        raise ValueError("source must be a supported media file")
    if source.name != source.name.replace("/", "").replace("\\", "") or len(source.name) > 200:
        raise ValueError("invalid file name")
    size = source.stat().st_size
    if not 1 <= size <= MAX_BYTES:
        raise ValueError("file size is outside receiver limits")
    digest = hashlib.sha256()
    with source.open("rb") as file:
        for block in iter(lambda: file.read(1024 * 1024), b""):
            digest.update(block)
    with socket.create_connection((host, port), timeout=10) as sock:
        sock.settimeout(60)
        write_utf(sock, "ZHU-SAT-1")
        write_utf(sock, pin)
        write_utf(sock, source.name)
        sock.sendall(struct.pack(">q", size))
        write_utf(sock, digest.hexdigest())
        with source.open("rb") as file:
            for block in iter(lambda: file.read(64 * 1024), b""):
                sock.sendall(block)
        response = read_utf(sock)
    if response != "OK":
        raise RuntimeError(response)
    return digest.hexdigest()


def main() -> None:
    parser = argparse.ArgumentParser(description="Send one media file to Xiaozhu's current LAN receiver")
    parser.add_argument("host", help="IP displayed in Xiaozhu's collection page")
    parser.add_argument("pin", help="six-digit PIN displayed in Xiaozhu")
    parser.add_argument("file", type=Path)
    args = parser.parse_args()
    checksum = send_file(args.host, args.pin, args.file)
    print(f"Sent {args.file.name}; SHA-256 {checksum}")


if __name__ == "__main__":
    main()
