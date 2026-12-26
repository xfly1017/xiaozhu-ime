"""Encrypted clipboard relay, running in the existing per-user service."""

import base64
import os
import queue
import threading
import time
import uuid
import socket
from clipboard_lan import PORT, receive, send

from cryptography.hazmat.primitives.ciphers.aead import AESGCM
from focus_sync import config, refreshed_token, request, transfer_encryption_key, transfer_auth_key


class ClipboardSync:
    def __init__(self, root, peers=lambda: [], sequence=None):
        self.root = root
        self.peers = peers
        self.sequence = sequence or (lambda: None)
        self.seen = set()
        self.lock = threading.Lock()
        self.incoming = queue.Queue()
        self.outgoing = queue.Queue()
        self.last_text = None
        self.last_id = None
        self.initialized = False
        self.running = True
        self.last_error = None
        self.last_tick = 0.0
        self.listener_thread = None
        self.worker_thread = None
        self.received_count = 0
        self.applied_count = 0
        self.skipped_changed_count = 0
        self.last_received_at = None
        self.last_applied_at = None
        self.device = config().get("deviceId")
        if not self.device:
            raise ValueError("sync device is not configured")

    def start(self):
        self.listener_thread = threading.Thread(target=self.listen, daemon=True)
        self.worker_thread = threading.Thread(target=self.worker, daemon=True)
        self.listener_thread.start()
        self.worker_thread.start()
        self.root.after(300, self.tick)

    def health(self):
        return {"listenerAlive": bool(self.listener_thread and self.listener_thread.is_alive()),
                "workerAlive": bool(self.worker_thread and self.worker_thread.is_alive()),
                "clipboardTickAge": round(time.monotonic() - self.last_tick, 1) if self.last_tick else None,
                "receivedCount": self.received_count, "appliedCount": self.applied_count,
                "skippedChangedCount": self.skipped_changed_count,
                "lastReceivedAt": self.last_received_at, "lastAppliedAt": self.last_applied_at,
                "lastErrorType": self.last_error}

    def accept(self, message):
        if message.get("deviceId") == self.device:
            return False
        message_id = message.get("messageId")
        if not isinstance(message_id, str) or len(message_id) > 80:
            return False
        with self.lock:
            if message_id in self.seen:
                return True
            blob = message["blob"]
            if not isinstance(blob, str) or len(blob) > 60000:
                return False
            sealed = base64.urlsafe_b64decode(blob + "=" * (-len(blob) % 4))
            value = AESGCM(transfer_encryption_key()).decrypt(sealed[:12], sealed[12:], b"focus-clipboard-v1").decode("utf-8")
            if len(value.encode("utf-8")) > 32000:
                return False
            if len(self.seen) >= 1024:
                self.seen.clear()
            self.seen.add(message_id)
            self.received_count += 1
            self.last_received_at = time.time()
            self.incoming.put((value, self.last_text, self.sequence()))
            return True

    def listen(self):
        try:
            with socket.socket() as server:
                server.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
                server.bind(("0.0.0.0", PORT))
                server.listen(4)
                server.settimeout(1)
                while self.running:
                    try:
                        connection, _ = server.accept()
                    except socket.timeout:
                        continue
                    with connection:
                        try:
                            receive(connection, transfer_auth_key(), self.accept)
                        except Exception:
                            pass
        except OSError as error:
            self.last_error = type(error).__name__

    def tick(self):
        if not self.running:
            return
        self.last_tick = time.monotonic()
        try:
            while True:
                item = self.incoming.get_nowait()
                value, expected = item[:2]
                expected_sequence = item[2] if len(item) > 2 else None
                try:
                    current = self.root.clipboard_get()
                except Exception:
                    current = None
                changed = self.sequence() != expected_sequence if expected_sequence is not None else current != expected
                if changed:
                    self.skipped_changed_count += 1
                    continue
                self.root.clipboard_clear()
                self.root.clipboard_append(value)
                self.last_text = value
                self.applied_count += 1
                self.last_applied_at = time.time()
        except queue.Empty:
            pass
        except Exception as error:
            self.last_error = type(error).__name__
        try:
            value = self.root.clipboard_get()
            if not self.initialized:
                self.last_text = value
                self.initialized = True
            if value != self.last_text:
                self.last_text = value
                if value and len(value.encode("utf-8")) <= 32000:
                    self.outgoing.put((time.monotonic(), value))
        except Exception:
            self.initialized = True
            self.last_text = None
        self.root.after(300, self.tick)

    def worker(self):
        try:
            key = transfer_encryption_key()
        except Exception as error:
            self.last_error = type(error).__name__
            return
        pending = None
        while self.running:
            try:
                while not self.outgoing.empty():
                    pending = self.outgoing.get_nowait()
                if pending is not None:
                    if time.monotonic() - pending[0] > 120:
                        pending = None
                        continue
                    nonce = os.urandom(12)
                    sealed = nonce + AESGCM(key).encrypt(nonce, pending[1].encode("utf-8"), b"focus-clipboard-v1")
                    message_id = uuid.uuid4().hex
                    blob = base64.urlsafe_b64encode(sealed).rstrip(b"=").decode("ascii")
                    message = {"deviceId": self.device, "messageId": message_id, "blob": blob}
                    peers = [peer for peer in self.peers() if peer.kind in ("android-ime", "windows-ime")]
                    delivered = 0
                    for peer in peers:
                        try:
                            send(peer.host, message, transfer_auth_key())
                            delivered += 1
                        except (OSError, ValueError, EOFError):
                            pass
                    if not peers or delivered != len(peers):
                        request("PUT", "/ime/sync/v1/clipboard", refreshed_token(), message)
                    self.last_id = message_id
                    pending = None
                _, result = request("GET", "/ime/sync/v1/clipboard", refreshed_token())
                message = result.get("message")
                if message and message["deviceId"] != self.device and message["messageId"] != self.last_id:
                    self.accept(message)
                    self.last_id = message["messageId"]
            except Exception as error:
                self.last_error = type(error).__name__
            time.sleep(2)
