"""Signed LAN presence for account-linked quick transfer pages."""

from __future__ import annotations

import base64
import hmac
import ipaddress
import json
import re
import secrets
import socket
import threading
import time
from dataclasses import dataclass

from focus_sync import config, transfer_auth_key


DISCOVERY_PORT = 18770
DEVICE_RE = re.compile(r"^[A-Za-z0-9_-]{16,80}$")
KINDS = {"windows-ime": 18767, "android-ime": 18766, "xiaozhu": 18765}


def encoded(value: bytes) -> str:
    return base64.urlsafe_b64encode(value).rstrip(b"=").decode("ascii")


def canonical(device: str, kind: str, port: int, nonce: str) -> bytes:
    return f"focus-discovery-v1\n{device}\n{kind}\n{port}\n{nonce}".encode("ascii")


def announce(device: str, kind: str, key: bytes) -> bytes:
    if not DEVICE_RE.fullmatch(device) or kind not in KINDS:
        raise ValueError("invalid local transfer identity")
    port = KINDS[kind]
    nonce = encoded(secrets.token_bytes(8))
    proof = encoded(hmac.digest(key, canonical(device, kind, port, nonce), "sha256"))
    return json.dumps({"v": 1, "id": device, "kind": kind, "port": port,
                       "nonce": nonce, "proof": proof}, separators=(",", ":")).encode("ascii")


@dataclass(frozen=True)
class Peer:
    device_id: str
    kind: str
    host: str
    port: int
    seen: float


def verify(packet: bytes, host: str, key: bytes, own_id: str,
           now: float | None = None) -> Peer | None:
    try:
        if len(packet) > 512 or not ipaddress.ip_address(host).is_private:
            return None
        data = json.loads(packet)
        if not isinstance(data, dict) or data.get("v") != 1:
            return None
        device, kind, port = data.get("id"), data.get("kind"), data.get("port")
        nonce, proof = data.get("nonce"), data.get("proof")
        if not isinstance(device, str) or not DEVICE_RE.fullmatch(device) or device == own_id or \
                not isinstance(kind, str) or kind not in KINDS or \
                type(port) is not int or port != KINDS[kind] or \
                not isinstance(nonce, str) or not re.fullmatch(r"[A-Za-z0-9_-]{11}", nonce) or \
                not isinstance(proof, str) or not re.fullmatch(r"[A-Za-z0-9_-]{43}", proof):
            return None
        expected = encoded(hmac.digest(key, canonical(device, kind, port, nonce), "sha256"))
        if not hmac.compare_digest(proof, expected):
            return None
        return Peer(device, kind, host, port, time.monotonic() if now is None else now)
    except (ValueError, TypeError, UnicodeDecodeError):
        return None


class LanDiscovery:
    def __init__(self, on_change):
        self.device_id = config().get("deviceId")
        if not isinstance(self.device_id, str) or not DEVICE_RE.fullmatch(self.device_id):
            raise ValueError("Windows device ID is missing; run focus_sync.py sync")
        self.key = transfer_auth_key()
        self.on_change = on_change
        self.peers: dict[str, Peer] = {}
        self.running = False
        self.sock: socket.socket | None = None

    def start(self):
        self.running = True
        threading.Thread(target=self._run, daemon=True).start()

    def stop(self):
        self.running = False
        if self.sock is not None:
            self.sock.close()

    def _run(self):
        try:
            with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
                sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
                sock.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
                sock.bind(("0.0.0.0", DISCOVERY_PORT))
                sock.settimeout(1)
                self.sock = sock
                next_announce = 0.0
                while self.running:
                    now = time.monotonic()
                    if now >= next_announce:
                        sock.sendto(announce(self.device_id, "windows-ime", self.key),
                                    ("255.255.255.255", DISCOVERY_PORT))
                        next_announce = now + 3
                    try:
                        packet, address = sock.recvfrom(1024)
                        peer = verify(packet, address[0], self.key, self.device_id)
                        if peer is not None:
                            old = self.peers.get(peer.device_id)
                            self.peers[peer.device_id] = peer
                            if old is None or old.host != peer.host:
                                self.on_change(list(self.peers.values()))
                    except socket.timeout:
                        pass
                    expired = [device for device, peer in self.peers.items() if
                               time.monotonic() - peer.seen > 10]
                    if expired:
                        for device in expired:
                            del self.peers[device]
                        self.on_change(list(self.peers.values()))
        except OSError as error:
            if self.running:
                self.on_change(error)
