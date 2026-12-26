import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch
import windows_rime_sync as sync


class NoticeTest(unittest.TestCase):
    def test_failure_skip_recovery(self):
        with tempfile.TemporaryDirectory() as root, patch.object(
            sync, '_exchange', side_effect=[True, ValueError(), None, ValueError(), True, ValueError()]
        ), patch.object(sync.subprocess, 'Popen') as notice:
            owner = SimpleNamespace(ROOT=Path(root))
            for failure, count in [(False,0),(True,1),(False,1),(True,1),(False,1),(True,2)]:
                if failure:
                    with self.assertRaises(ValueError):
                        sync.sync(owner, None, force=True)
                else:
                    sync.sync(owner, None, force=True)
                self.assertEqual(count, notice.call_count)

    def test_interval_skips_second_run(self):
        with tempfile.TemporaryDirectory() as root, patch.object(
            sync, '_exchange', return_value=True
        ) as exchange, patch.object(sync.subprocess, 'Popen') as notice:
            owner = SimpleNamespace(ROOT=Path(root))
            sync.sync(owner, None)
            sync.sync(owner, None)
            self.assertEqual(exchange.call_count, 1)
            self.assertEqual(notice.call_count, 0)
            self.assertTrue((Path(root)/'rime-sync-ok').exists())

    def test_only_child_is_quiet(self):
        with patch.object(sync.subprocess, 'run') as run:
            sync.native()
            self.assertEqual(run.call_args.kwargs['env']['XIAOZHU_BACKGROUND_SYNC'], '1')
            self.assertNotIn('XIAOZHU_BACKGROUND_SYNC', sync.os.environ)
