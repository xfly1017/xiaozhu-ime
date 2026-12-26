"""Stage an immutable TSF build for review after tests pass.

Copies only build outputs. User data and private app files are never included.
"""

import argparse
import hashlib
import json
from pathlib import Path
import shutil


def digest(path):
    h = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            h.update(block)
    return h.hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    source = args.build.resolve() / "bin"
    output = args.output.resolve()
    if output.exists():
        parser.error(f"output already exists: {output}")
    names = (
        "focus_tsf.dll", "focus-register.exe", "focus_tsf_engine_probe.exe",
        "focus_core_merge.exe",
        "focus.ico",
        "resources/share/focus_aosp.dict.yaml",
        "resources/share/focus_general.dict.yaml",
        "resources/share/focus_shared.dict.yaml",
        "resources/share/context-trigrams.tsv",
    )
    for name in names:
        if not (source / name).is_file():
            parser.error(f"missing build output: {source / name}")
    output.mkdir(parents=True)
    hashes = {}
    for name in names:
        target = output / name
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(source / name, target)
        hashes[name] = digest(target)
    (output / "manifest.json").write_text(
        json.dumps({"source_build": str(args.build.resolve()),
                    "files_sha256": hashes}, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8",
    )
    print(output)
    print("Run verify_tsf_install.py after registration and restart.")


if __name__ == "__main__":
    main()
