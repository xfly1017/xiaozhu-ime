"""Bounded authenticated framing for the clipboard LAN channel."""

import hmac
import json
import socket
import struct
import time

PORT = 18771
MAX_PACKET = 62000


def read_exact(connection, size):
    result = bytearray()
    while len(result) < size:
        part = connection.recv(size - len(result))
        if not part:
            raise EOFError("incomplete clipboard frame")
        result.extend(part)
    return bytes(result)


def encode(message, key, now=None):
    payload = json.dumps({"v": 1, "created": int(time.time() if now is None else now),
                          "message": message}, separators=(",", ":"), sort_keys=True).encode("utf-8")
    if len(payload) > MAX_PACKET:
        raise ValueError("clipboard frame too large")
    proof = hmac.digest(key, b"focus-clipboard-lan-v1\n" + payload, "sha256")
    return struct.pack("!I", len(payload)) + payload + proof


def receive(connection, key, accept, now=None):
    connection.settimeout(2)
    size = struct.unpack("!I", read_exact(connection, 4))[0]
    if not 1 <= size <= MAX_PACKET:
        raise ValueError("invalid clipboard frame size")
    payload = read_exact(connection, size)
    proof = read_exact(connection, 32)
    expected = hmac.digest(key, b"focus-clipboard-lan-v1\n" + payload, "sha256")
    if not hmac.compare_digest(proof, expected):
        raise ValueError("invalid clipboard frame proof")
    data = json.loads(payload)
    current = time.time() if now is None else now
    if not isinstance(data, dict) or data.get("v") != 1 or type(data.get("created")) is not int or abs(current - data["created"]) > 120:
        raise ValueError("expired clipboard frame")
    message = data.get("message")
    if not isinstance(message, dict) or not accept(message):
        raise ValueError("clipboard message rejected")
    connection.sendall(hmac.digest(key, b"focus-clipboard-ack-v1\n" + proof, "sha256"))


def send(host, message, key):
    packet = encode(message, key)
    with socket.create_connection((host, PORT), timeout=2) as connection:
        connection.settimeout(2)
        connection.sendall(packet)
        expected = hmac.digest(key, b"focus-clipboard-ack-v1\n" + packet[-32:], "sha256")
        if not hmac.compare_digest(read_exact(connection, 32), expected):
            raise ValueError("invalid clipboard acknowledgement")
