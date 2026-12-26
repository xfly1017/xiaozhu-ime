"""Wire-level check for the independent Windows transfer sender."""

import base64
import hashlib
import hmac
import socket
import struct
import tempfile
import threading
import unittest
from pathlib import Path
from unittest.mock import patch

from cryptography.hazmat.primitives.ciphers.aead import AESGCM

import send_account_transfer as sender
from receive_account_transfer import receive_file
from lan_discovery import announce, verify
from send_to_xiaozhu import read_exact, read_utf, write_utf


class TransferWireTest(unittest.TestCase):
    def test_discovery_accepts_only_same_account_signature(self):
        packet = announce("android_device_123", "android-ime", b"a" * 32)
        peer = verify(packet, "192.168.1.2", b"a" * 32, "windows_device_123")
        self.assertIsNotNone(peer)
        self.assertEqual((peer.kind, peer.port), ("android-ime", 18766))
        self.assertIsNone(verify(packet, "192.168.1.2", b"b" * 32,
                                 "windows_device_123"))
        self.assertIsNone(verify(packet, "8.8.8.8", b"a" * 32,
                                 "windows_device_123"))

    def test_windows_sender_to_windows_receiver_uses_same_protocol(self):
        auth_key = b"a" * 32
        encryption_key = b"b" * 32
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            source = root / "正念钟.mp3"
            source.write_bytes(b"audio sample" * 1000)
            received = root / "received"
            received.mkdir()
            with socket.socket() as listener:
                listener.bind(("127.0.0.1", 0))
                listener.listen(1)
                result = []

                def receiver():
                    with listener.accept()[0] as conn:
                        result.append(receive_file(conn, received, auth_key, encryption_key))

                thread = threading.Thread(target=receiver)
                thread.start()
                with patch.object(sender, "config", return_value={"deviceId": "windows_device_123"}), \
                     patch.object(sender, "transfer_auth_key", return_value=auth_key), \
                     patch.object(sender, "transfer_encryption_key", return_value=encryption_key):
                    sender.send_file("127.0.0.1", source, listener.getsockname()[1])
                thread.join(timeout=5)
                self.assertFalse(thread.is_alive())
                self.assertEqual(result[0].read_bytes(), source.read_bytes())

    def test_encrypted_file_and_authenticated_receipt(self):
        auth_key = b"a" * 32
        encryption_key = b"b" * 32
        source_bytes = b"audio sample" * 1000
        received = []
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "正念钟.mp3"
            path.write_bytes(source_bytes)
            with socket.socket() as listener:
                listener.bind(("127.0.0.1", 0))
                listener.listen(1)
                port = listener.getsockname()[1]

                def receiver():
                    with listener.accept()[0] as conn:
                        self.assertEqual(read_utf(conn), "FOCUS-TRANSFER-1")
                        device = read_utf(conn)
                        name = read_utf(conn)
                        size = struct.unpack(">q", read_exact(conn, 8))[0]
                        checksum = read_utf(conn)
                        nonce_text = read_utf(conn)
                        proof = read_utf(conn)
                        header = f"focus-transfer-v1\n{device}\n{name}\n{size}\n{checksum}\n{nonce_text}".encode()
                        self.assertEqual(proof, sender.encoded(hmac.digest(auth_key, header, "sha256")))
                        write_utf(conn, "READY")
                        nonce = base64.urlsafe_b64decode(nonce_text + "=")
                        plain_parts = []
                        remaining = size
                        index = 0
                        while remaining:
                            length = min(64 * 1024, remaining)
                            counter = struct.pack(">I", index)
                            sealed = read_exact(conn, length + 16)
                            plain_parts.append(AESGCM(encryption_key).decrypt(
                                nonce + counter, sealed, header + counter))
                            remaining -= length
                            index += 1
                        plain = b"".join(plain_parts)
                        self.assertEqual(hashlib.sha256(plain).hexdigest(), checksum)
                        received.append((name, plain))
                        receipt = sender.encoded(hmac.digest(auth_key,
                            f"OK\n{nonce_text}\n{checksum}".encode(), "sha256"))
                        write_utf(conn, "OK:" + receipt)

                thread = threading.Thread(target=receiver)
                thread.start()
                with patch.object(sender, "config", return_value={"deviceId": "windows_device_123"}), \
                     patch.object(sender, "transfer_auth_key", return_value=auth_key), \
                     patch.object(sender, "transfer_encryption_key", return_value=encryption_key):
                    checksum = sender.send_file("127.0.0.1", path, port)
                thread.join(timeout=5)
                self.assertFalse(thread.is_alive())
                self.assertEqual(checksum, hashlib.sha256(source_bytes).hexdigest())
                self.assertEqual(received, [("正念钟.mp3", source_bytes)])


if __name__ == "__main__":
    unittest.main()
