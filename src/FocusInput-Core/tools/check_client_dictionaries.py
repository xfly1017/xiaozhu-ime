"""Check that the Android and Windows packages contain identical word data."""

from __future__ import annotations

import argparse
from collections import Counter
from pathlib import Path
import hashlib


def entries(path: Path) -> Counter[tuple[str, str, int]]:
    text = path.read_text(encoding="utf-8-sig").splitlines()
    if "..." not in text:
        raise ValueError(f"missing dictionary body: {path}")
    result: Counter[tuple[str, str, int]] = Counter()
    for line in text[text.index("...") + 1 :]:
        if not line or line.startswith("#"):
            continue
        fields = line.split("\t")
        if len(fields) < 3:
            raise ValueError(f"invalid dictionary row: {path}")
        word, pinyin, weight = fields[:3]
        if not weight.isdecimal():
            continue
        result[(word, pinyin.replace("ü", "v"), int(weight))] += 1
    return result


def main() -> None:
    parser = argparse.ArgumentParser()
    root = Path(__file__).resolve().parents[2]
    parser.add_argument("--android-root", type=Path, default=root / "Zhu-IME")
    parser.add_argument("--windows-root", type=Path, default=root / "FocusInput-Windows")
    args = parser.parse_args()
    pairs = (
        ("aosp_pinyin.dict.yaml", "focus_aosp.dict.yaml"),
        ("general_pinyin.dict.yaml", "focus_general.dict.yaml"),
        ("shared_pinyin.dict.yaml", "focus_shared.dict.yaml"),
    )
    for android_name, windows_name in pairs:
        android = entries(args.android_root / "app/src/main/assets/ime" / android_name)
        windows = entries(args.windows_root / "resources/dictionary" / windows_name)
        if android != windows:
            missing = android - windows
            extra = windows - android
            raise ValueError(
                f"{android_name}: mismatch; missing={len(missing)}, extra={len(extra)}"
            )
        print(f"{android_name}: {sum(android.values())} matching entries")
    android_model = args.android_root / 'app/src/main/assets/ime/word-model.bin'
    windows_model = args.windows_root / 'resources/dictionary/word-model.bin'
    for model in (android_model, windows_model):
        if not model.is_file(): raise FileNotFoundError(model)
    android_digest = hashlib.file_digest(android_model.open('rb'), 'sha256').hexdigest()
    windows_digest = hashlib.file_digest(windows_model.open('rb'), 'sha256').hexdigest()
    if android_digest != windows_digest: raise ValueError('word model mismatch')
    print(f'word-model.bin: matching SHA-256 {android_digest}')


if __name__ == "__main__":
    main()
