"""Create a private local test-account configuration without printing secrets."""

import os
import secrets
from pathlib import Path


def main():
    target = Path(__file__).with_name(".env.test")
    flags = os.O_WRONLY | os.O_CREAT | os.O_EXCL
    descriptor = os.open(target, flags, 0o600)
    try:
        with os.fdopen(descriptor, "w", encoding="ascii", newline="\n") as output:
            output.write("IME_SYNC_TEST_MODE=1\n")
            output.write(f"IME_SYNC_SECRET={secrets.token_urlsafe(48)}\n")
            output.write(f"IME_SYNC_TEST_TOKEN={secrets.token_urlsafe(48)}\n")
    except BaseException:
        target.unlink(missing_ok=True)
        raise
    print(f"Created private test configuration: {target}")


if __name__ == "__main__":
    main()
