"""Verify the Windows AES-GCM bridge used by encrypted knowledge sync."""

import os
import subprocess
import tempfile
import unittest
from pathlib import Path


CRYPTO = Path(__file__).resolve().parents[1] / "build-core-release/bin/focus_knowledge_crypto.exe"


def run(mode: str, data: bytes) -> subprocess.CompletedProcess:
    return subprocess.run([str(CRYPTO), mode], input=data, capture_output=True)


class KnowledgeCryptoTests(unittest.TestCase):
    def test_roundtrip_and_authentication(self):
        self.assertTrue(CRYPTO.is_file())
        key = os.urandom(32)
        plain = "中文词库\tzhongwenciku\n".encode("utf-8")
        encrypted = run("encrypt", key + plain)
        self.assertEqual(encrypted.returncode, 0)
        self.assertNotIn(plain, encrypted.stdout)
        decrypted = run("decrypt", key + encrypted.stdout)
        self.assertEqual(decrypted.returncode, 0)
        self.assertEqual(decrypted.stdout, plain)
        tampered = bytearray(encrypted.stdout)
        tampered[-1] ^= 1
        self.assertNotEqual(run("decrypt", key + tampered).returncode, 0)
        self.assertNotEqual(run("decrypt", os.urandom(32) + encrypted.stdout).returncode, 0)

    def test_java_android_format_interoperability(self):
        java_home = Path(r"D:\dev\Android Studio\jbr\bin")
        with tempfile.TemporaryDirectory(prefix="focus-knowledge-test-") as temporary:
            source = Path(__file__).with_name("KnowledgeCryptoInterop.java")
            subprocess.run([str(java_home / "javac.exe"), "-d", temporary, str(source)],
                           check=True, capture_output=True)
            def java(mode: str, value: bytes) -> bytes:
                return subprocess.run([str(java_home / "java.exe"), "-cp", temporary,
                                       "KnowledgeCryptoInterop", mode], input=value,
                                      capture_output=True, check=True).stdout
            key = os.urandom(32)
            plain = "三个牛\t犇\n".encode("utf-8")
            self.assertEqual(run("decrypt", key + java("encrypt", key + plain)).stdout, plain)
            encrypted = run("encrypt", key + plain)
            self.assertEqual(java("decrypt", key + encrypted.stdout), plain)


if __name__ == "__main__":
    unittest.main()
