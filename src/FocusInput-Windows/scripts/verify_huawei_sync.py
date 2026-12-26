"""Print only bounded sync evidence; never print account credentials or full text."""

from __future__ import annotations

import argparse
import subprocess
import xml.etree.ElementTree as ET

import focus_sync


def selected(snapshot: str, word: str) -> int:
    for line in snapshot.splitlines():
        fields = line.split("\t")
        if len(fields) == 3 and fields[:2] == ["S", word]:
            return int(fields[2])
    return 0


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--serial", required=True)
    args = parser.parse_args()
    result = subprocess.run(
        ["adb", "-s", args.serial, "shell", "run-as", "co.heyin.focusime",
         "cat", "shared_prefs/ime_sync.xml"],
        capture_output=True, check=True, timeout=10,
    )
    root = ET.fromstring(result.stdout.decode("utf-8"))
    android_account = next((node.text or "" for node in root.findall("string")
                            if node.attrib.get("name") == "accountLearning"), "")
    _, response = focus_sync.request("GET", "/ime/sync/v1/learning",
                                     focus_sync.refreshed_token())
    snapshots = response["snapshots"]
    windows = next((item["learning"] for item in snapshots
                    if item["deviceId"].startswith("windows_")), "")
    android = next((item["learning"] for item in snapshots
                    if not item["deviceId"].startswith("windows_")), "")
    windows_account = focus_sync.ACCOUNT.read_text(encoding="utf-8")
    print(f"Server device snapshots: {len(snapshots)}")
    print(f"Windows local 你好 selections: {selected(windows, '你好')}")
    print(f"Android local 你好 selections: {selected(android, '你好')}")
    print(f"Windows account 你好 selections: {selected(windows_account, '你好')}")
    print(f"Android account 你好 selections: {selected(android_account, '你好')}")
    print(f"Android account snapshot stored: {android_account.startswith('focus-learning-v1')}")


if __name__ == "__main__":
    main()
