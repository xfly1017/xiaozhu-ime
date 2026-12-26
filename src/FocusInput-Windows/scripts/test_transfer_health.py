import tempfile
import unittest
import json
from pathlib import Path
from unittest.mock import patch

import focus_sync


class RecoveryTests(unittest.TestCase):
    def test_health_distinguishes_stale_dead_and_confirmation(self):
        self.assertTrue(focus_sync._stale_transfer_service({'updatedAt': 100, 'clipboard': {}}, 221))
        self.assertTrue(focus_sync._stale_transfer_service({'updatedAt': 200, 'clipboard': {'listenerAlive': False}}, 201))
        self.assertFalse(focus_sync._stale_transfer_service({'updatedAt': 100, 'confirming': True}, 500))
        self.assertFalse(focus_sync._stale_transfer_service({'updatedAt': 200, 'clipboard': {'listenerAlive': True, 'workerAlive': True}}, 201))

    def test_first_stale_observation_does_not_kill(self):
        with tempfile.TemporaryDirectory() as directory, patch.object(focus_sync, 'ROOT', Path(directory)), \
             patch('focus_sync.subprocess.run') as run:
            self.assertFalse(focus_sync._recover_stale_transfer({'pid': 123, 'updatedAt': 1}, 500))
            run.assert_not_called()
            self.assertEqual(json.loads((Path(directory) / 'transfer-service-recovery.json').read_text())['pid'], 123)

    def test_existing_listener_is_not_restarted(self):
        with tempfile.TemporaryDirectory() as directory:
            app = Path(directory)
            (app / 'focus-quick-transfer.exe').touch()
            with patch.object(focus_sync, 'APP', app), \
                 patch.dict(focus_sync.os.environ, {'ProgramFiles':str(app)}), \
                 patch('focus_sync.socket.create_connection'), \
                 patch('focus_sync.subprocess.Popen') as launch:
                self.assertTrue(focus_sync.ensure_transfer_service())
                launch.assert_not_called()

    def test_missing_receiver_starts_hidden_service(self):
        with tempfile.TemporaryDirectory() as directory:
            app = Path(directory)
            (app / 'focus-quick-transfer.exe').touch()
            with patch.object(focus_sync, 'APP', app), \
                 patch.dict(focus_sync.os.environ, {'ProgramFiles':str(app)}), \
                 patch('focus_sync.socket.create_connection', side_effect=ConnectionRefusedError), \
                 patch.object(focus_sync.kernel32, 'OpenMutexW', return_value=0), \
                 patch('focus_sync.subprocess.Popen') as launch:
                self.assertTrue(focus_sync.ensure_transfer_service())
                self.assertEqual(launch.call_args.args[0], [str(app / 'focus-quick-transfer.exe'), '--service'])
                self.assertEqual(launch.call_args.kwargs['creationflags'], focus_sync.subprocess.CREATE_NO_WINDOW)

    def test_uninstalled_receiver_does_not_break_learning_sync(self):
        with tempfile.TemporaryDirectory() as directory, \
             patch.object(focus_sync, 'APP', Path(directory)), \
             patch.dict(focus_sync.os.environ, {'ProgramFiles':directory}), \
             patch('focus_sync.subprocess.Popen') as launch:
            self.assertFalse(focus_sync.ensure_transfer_service())
            launch.assert_not_called()
