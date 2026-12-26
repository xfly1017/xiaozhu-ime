"""Cross-check the Windows prototype against Zhu-IME's small dictionary cases."""

import importlib.util
from pathlib import Path
import unittest


PROBE = Path(__file__).resolve().parents[1] / "tools/mobile-candidate-probe.py"
spec = importlib.util.spec_from_file_location("mobile_candidate_probe", PROBE)
module = importlib.util.module_from_spec(spec)
import sys
sys.modules[spec.name] = module
spec.loader.exec_module(module)


class MobileCandidateProbeTest(unittest.TestCase):
    def setUp(self):
        # Same small word set used by Zhu-IME PinyinDictionaryTest.
        self.probe = module.MobileCandidateProbe([
            module.Entry("刚刚", "gang gang", "ganggang", 500),
            module.Entry("哥哥", "ge ge", "gege", 900),
            module.Entry("公共", "gong gong", "gonggong", 800),
            module.Entry("中国", "zhong guo", "zhongguo", 700),
            module.Entry("高", "gao", "gao", 2000),
        ])

    def test_full_spelling_precedes_abbreviations(self):
        self.assertEqual("刚刚", self.probe.candidates("ganggang")[0])
        self.assertIn("刚刚", self.probe.candidates("gangg"))
        self.assertIn("中国", self.probe.candidates("zhg"))

    def test_selection_changes_two_letter_order(self):
        self.assertEqual("哥哥", self.probe.candidates("gg")[0])
        for _ in range(4):
            self.probe.select("刚刚")
        self.assertEqual("刚刚", self.probe.candidates("gg")[0])

    def test_no_unconfirmed_sentence_from_frequency(self):
        self.assertNotIn("刚刚中国", self.probe.candidates("ganggangzhongguo"))


if __name__ == "__main__":
    unittest.main()
