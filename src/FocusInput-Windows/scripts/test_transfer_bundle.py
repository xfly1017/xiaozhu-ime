import tempfile
import unittest
from pathlib import Path

from transfer_bundle import copy_bundle


class BundleTests(unittest.TestCase):
    def test_incomplete_runtime_preserves_installed_executable(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory); source = root / 'source'; target = root / 'target'
            source.mkdir(); target.mkdir()
            (source / 'focus-quick-transfer.exe').write_bytes(b'MEI\x0c\x0b\x0a\x0b\x0e')
            (target / 'focus-quick-transfer.exe').write_bytes(b'existing')
            with self.assertRaises(FileNotFoundError): copy_bundle(source, target)
            self.assertEqual((target / 'focus-quick-transfer.exe').read_bytes(), b'existing')

    def test_runtime_and_executable_are_installed_together_without_touching_other_data(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory); source = root / 'source'; target = root / 'target'
            runtime = source / 'transfer-runtime'; runtime.mkdir(parents=True); target.mkdir()
            for name in ('base_library.zip', 'python313.dll', 'file_page.html'):
                (runtime / name).write_bytes(b'fixture')
            executable = b'exeMEI\x0c\x0b\x0a\x0b\x0e'
            (source / 'focus-quick-transfer.exe').write_bytes(executable)
            (target / 'learning-v1.tsv').write_bytes(b'user fixture')
            copy_bundle(source, target)
            self.assertTrue((target / 'transfer-runtime/python313.dll').is_file())
            self.assertEqual((target / 'focus-quick-transfer.exe').read_bytes(), executable)
            self.assertEqual((target / 'learning-v1.tsv').read_bytes(), b'user fixture')
