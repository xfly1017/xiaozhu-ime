import queue
import unittest
from unittest.mock import patch

from clipboard_sync import ClipboardSync


class Root:
    def __init__(self):
        self.text = "existing local copy"

    def clipboard_get(self):
        if self.text is None:
            raise LookupError("clipboard contains no text format")
        return self.text

    def clipboard_clear(self):
        self.text = ""

    def clipboard_append(self, value):
        self.text = value

    def after(self, *_):
        pass


class ClipboardTests(unittest.TestCase):
    def setUp(self):
        self.root = Root()
        with patch("clipboard_sync.config", return_value={"deviceId": "windows_device_123"}):
            self.sync = ClipboardSync(self.root)

    def test_startup_does_not_upload_existing_clipboard(self):
        self.sync.tick()
        self.assertTrue(self.sync.outgoing.empty())
        self.root.text = "new copy"
        self.sync.tick()
        self.assertEqual(self.sync.outgoing.get_nowait()[1], "new copy")

    def test_remote_application_does_not_echo(self):
        self.sync.tick()
        self.sync.incoming.put(("remote copy", self.root.text))
        self.sync.tick()
        self.assertEqual(self.root.text, "remote copy")
        self.assertTrue(self.sync.outgoing.empty())

    def test_local_copy_wins_over_queued_remote_message(self):
        self.sync.tick()
        self.sync.incoming.put(("remote copy", self.root.text))
        self.root.text = "newer local copy"
        self.sync.tick()
        self.assertEqual(self.root.text, "newer local copy")
        self.assertEqual(self.sync.outgoing.get_nowait()[1], "newer local copy")

    def test_clipboard_write_failure_keeps_polling_and_reports_only_error_type(self):
        self.sync.tick()
        self.sync.incoming.put(("synthetic copy", self.root.text))
        with patch.object(self.root, "clipboard_append", side_effect=RuntimeError("private details")), \
             patch.object(self.root, "after") as after:
            self.sync.tick()
            after.assert_called_once_with(300, self.sync.tick)
        self.assertEqual(self.sync.health()["lastErrorType"], "RuntimeError")
        self.assertNotIn("private details", str(self.sync.health()))

    def test_existing_file_clipboard_does_not_block_new_remote_text(self):
        self.sync.tick()
        self.root.text = None
        self.sync.sequence = lambda: 12
        self.sync.incoming.put(("new remote copy", "stale previous text", 12))
        self.sync.tick()
        self.assertEqual(self.root.text, "new remote copy")
        self.assertEqual(self.sync.health()["appliedCount"], 1)

    def test_new_file_copy_after_remote_arrival_wins(self):
        self.sync.tick()
        self.sync.incoming.put(("remote copy", self.root.text, 12))
        self.root.text = None
        self.sync.sequence = lambda: 13
        self.sync.tick()
        self.assertIsNone(self.root.text)
        self.assertEqual(self.sync.health()["skippedChangedCount"], 1)

    def test_nontext_clipboard_clears_stale_text_baseline(self):
        self.sync.tick()
        self.root.text = None
        self.sync.tick()
        self.assertIsNone(self.sync.last_text)


if __name__ == "__main__":
    unittest.main()
