"""Encrypted knowledge fetch must populate the same index used by the TSF core."""

import base64
import json
import os
import subprocess
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from scripts import focus_sync


BIN = Path(__file__).resolve().parents[1] / "build-core-release/bin"


class KnowledgeSyncTests(unittest.TestCase):
    def test_recovery_key_roundtrip_does_not_replace_another_key(self):
        with tempfile.TemporaryDirectory(prefix="focus-knowledge-key-") as temporary:
            key_file = Path(temporary) / "protected.dat"
            recovery = Path(temporary) / "recovery.txt"
            with patch.object(focus_sync, "KNOWLEDGE_KEY", key_file):
                first = focus_sync.knowledge_key()
                focus_sync.export_knowledge_key(recovery)
                key_file.unlink()
                focus_sync.import_knowledge_key(recovery)
                self.assertEqual(focus_sync.knowledge_key(), first)
                recovery.write_text(base64.urlsafe_b64encode(os.urandom(32)).decode(),
                                    encoding="ascii")
                with self.assertRaises(ValueError):
                    focus_sync.import_knowledge_key(recovery)

    def test_encrypted_snapshot_becomes_valid_local_index(self):
        key = os.urandom(32)
        index = "嗔\tchen\n"
        document = json.dumps({"version": 1, "packs": [], "index": index},
                              ensure_ascii=False).encode("utf-8")
        encrypted = subprocess.run([str(BIN / "focus_knowledge_crypto.exe"), "encrypt"],
                                   input=key + document, capture_output=True, check=True).stdout
        blob = "focus-knowledge-v1." + base64.urlsafe_b64encode(encrypted).rstrip(b"=").decode()
        with tempfile.TemporaryDirectory(prefix="focus-knowledge-sync-") as temporary:
            target = Path(temporary) / "knowledge-v1.tsv"
            with patch.object(focus_sync, "KNOWLEDGE_KEY", Path(temporary) / "key.dat"), \
                 patch.object(focus_sync, "KNOWLEDGE", target), \
                 patch.object(focus_sync, "APP", BIN), \
                 patch.object(focus_sync, "knowledge_key", return_value=key), \
                 patch.object(focus_sync, "request", return_value=(200, {"blob": blob})):
                focus_sync.KNOWLEDGE_KEY.write_bytes(b"test-marker")
                focus_sync.sync_knowledge("test-token")
                self.assertEqual(target.read_text(encoding="utf-8"), index)


if __name__ == "__main__":
    unittest.main()
