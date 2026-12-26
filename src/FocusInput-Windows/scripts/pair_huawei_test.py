"""Exercise the installed Android deep link without printing pairing secrets."""

from __future__ import annotations

import argparse
import subprocess
import time
import urllib.parse

import focus_sync


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--serial", required=True)
    args = parser.parse_args()
    _, pair = focus_sync.request("POST", "/ime/sync/v1/pairings",
                                  focus_sync.refreshed_token())
    uri = ("focusime://pair?" + urllib.parse.urlencode({
        "base": focus_sync.config()["server"],
        "id": pair["pairId"],
        "secret": pair["claimSecret"],
    }))
    subprocess.run(
        ["adb", "-s", args.serial, "shell", "am", "start", "-a",
         "android.intent.action.VIEW", "-d", f"'{uri}'"],
        capture_output=True, text=True, check=True, timeout=15)
    for _ in range(30):
        time.sleep(2)
        status, value = focus_sync.request(
            "GET", "/ime/sync/v1/pairings/" + pair["pairId"],
            headers={"X-Ime-Pair-Secret": pair["pollSecret"]})
        if status == 200 and value.get("status") == "claimed":
            print("Android claimed the account pairing")
            break
    else:
        raise TimeoutError("Android did not claim the account pairing")
    for _ in range(20):
        time.sleep(2)
        _, state = focus_sync.request("GET", "/ime/sync/v1/learning",
                                       focus_sync.refreshed_token())
        if len(state["snapshots"]) >= 2:
            print(f"Account contains {len(state['snapshots'])} device snapshots")
            return
    raise TimeoutError("Android paired but did not upload a learning snapshot")


if __name__ == "__main__":
    main()
