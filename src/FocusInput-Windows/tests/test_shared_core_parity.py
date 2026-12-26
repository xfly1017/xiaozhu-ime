"""Compare the portable core with the existing mobile-rule probe on real data."""

from __future__ import annotations

import importlib.util
import subprocess
import sys
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
CORE_ROOT = ROOT.parent / "FocusInput-Core"
PROBE = ROOT / "tools/mobile-candidate-probe.py"
CORE_PROBE = CORE_ROOT / "build/Release/focus_core_probe.exe"
DICTIONARIES = [
    ROOT / "resources/dictionary/focus_aosp.dict.yaml",
    ROOT / "resources/dictionary/focus_general.dict.yaml",
    ROOT / "resources/dictionary/focus_shared.dict.yaml",
]
CODES = ["nihao", "gg", "gangg", "zhg", "nizaishimeya", "64426"]

spec = importlib.util.spec_from_file_location("mobile_candidate_probe", PROBE)
mobile = importlib.util.module_from_spec(spec)
sys.modules[spec.name] = mobile
spec.loader.exec_module(mobile)


class SharedCoreParityTest(unittest.TestCase):
    def test_candidate_order(self) -> None:
        self.assertTrue(CORE_PROBE.is_file(), f"Build {CORE_PROBE} first")
        result = subprocess.run(
            [str(CORE_PROBE), *map(str, DICTIONARIES), *CODES],
            capture_output=True,
            check=True,
            encoding="utf-8",
        )
        actual = {}
        for line in result.stdout.splitlines():
            code, *words = line.split("\t")
            actual[code] = words
        reference = mobile.MobileCandidateProbe(mobile.load_entries())
        for code in CODES[:4]:
            with self.subTest(code=code):
                self.assertEqual(reference.candidates(code)[:10], actual[code])
        self.assertEqual("你在", actual["nizaishimeya"][0])


if __name__ == "__main__":
    unittest.main()
