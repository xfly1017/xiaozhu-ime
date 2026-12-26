"""Compare the shared core's real-dictionary order with Android's Kotlin reference."""

from __future__ import annotations

import argparse
import subprocess
import xml.etree.ElementTree as ET
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
ANDROID = ROOT.parent / "Zhu-IME"


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--probe", type=Path,
                        default=ROOT / "build-parity/Release/focus_core_probe.exe")
    args = parser.parse_args()
    subprocess.run([str(ANDROID / "gradlew.bat"), ":app:testDebugUnitTest",
                    "--tests", "co.heyin.xiaozhu.ime.SharedCoreReferenceTest",
                    "--no-daemon"], cwd=ANDROID, capture_output=True, check=True)
    report = ANDROID / ("app/build/test-results/testDebugUnitTest/"
                        "TEST-co.heyin.xiaozhu.ime.SharedCoreReferenceTest.xml")
    reference = {}
    details = {}
    preedits = {}
    segments = {}
    for line in (ET.parse(report).getroot().findtext("system-out") or "").splitlines():
        fields = line.split("\t")
        if fields[0] == "FOCUS_REFERENCE":
            reference[fields[1]] = fields[2:]
        elif fields[0] == "FOCUS_DETAIL":
            details[fields[1]] = fields[2:]
        elif fields[0] == "FOCUS_PREEDIT":
            preedits[fields[1]] = fields[2]
        elif fields[0] == "FOCUS_SEGMENTS":
            segments[fields[1]] = [value for value in fields[2:] if value]
    if not reference:
        raise RuntimeError("Android reference output missing")
    dictionaries = [ANDROID / f"app/src/main/assets/ime/{name}"
                    for name in ("aosp_pinyin.dict.yaml", "general_pinyin.dict.yaml",
                                 "shared_pinyin.dict.yaml")]
    result = subprocess.run([str(args.probe), *map(str, dictionaries), *reference],
                            capture_output=True, check=True, encoding="utf-8")
    actual = {fields[0]: fields[1:] for line in result.stdout.splitlines()
              if (fields := line.split("\t"))}
    failures = {code: (words, actual.get(code)) for code, words in reference.items()
                if words != actual.get(code)}
    if failures:
        for code, (expected, found) in failures.items():
            print(f"{code}: Android={expected} core={found}")
        raise SystemExit(1)
    result = subprocess.run([str(args.probe), *map(str, dictionaries), "--details", *details],
                            capture_output=True, check=True, encoding="utf-8")
    actual_details = {fields[0]: fields[1:] for line in result.stdout.splitlines()
                      if (fields := line.split("\t"))}
    detail_failures = {code: (value, actual_details.get(code))
                       for code, value in details.items()
                       if value != actual_details.get(code)}
    if detail_failures:
        for code, (expected, found) in detail_failures.items():
            print(f"{code}: Android details={expected} core={found}")
        raise SystemExit(1)
    result = subprocess.run([str(args.probe), *map(str, dictionaries), "--preedit", *preedits],
                            capture_output=True, check=True, encoding="utf-8")
    actual_preedits = dict(line.split("\t", 1) for line in result.stdout.splitlines())
    preedit_failures = {code: (value, actual_preedits.get(code))
                        for code, value in preedits.items()
                        if value != actual_preedits.get(code)}
    if preedit_failures:
        for code, (expected, found) in preedit_failures.items():
            print(f"{code}: Android preedit={expected!r} core={found!r}")
        raise SystemExit(1)
    result = subprocess.run([str(args.probe), *map(str, dictionaries), "--segments", *segments],
                            capture_output=True, check=True, encoding="utf-8")
    actual_segments = {fields[0]: fields[1:] for line in result.stdout.splitlines()
                       if (fields := line.split("\t"))}
    segment_failures = {code: (value, actual_segments.get(code))
                        for code, value in segments.items()
                        if value != actual_segments.get(code)}
    if segment_failures:
        for code, (expected, found) in segment_failures.items():
            print(f"{code}: Android segments={expected} core={found}")
        raise SystemExit(1)
    print(f"Matched Android candidates and remaining codes for {len(reference)} inputs, "
          f"preedit for {len(preedits)}, segments for {len(segments)}")


if __name__ == "__main__":
    main()
