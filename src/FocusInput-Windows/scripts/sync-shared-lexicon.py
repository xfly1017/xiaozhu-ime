#!/usr/bin/env python3
"""Build both IME dictionaries from one reviewed, UTF-8 TSV source."""

import argparse
import hashlib
import re
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT.parent / "FocusInput-Core/data/shared_words.tsv"
SUPPLEMENT = ROOT.parent / "FocusInput-Core/data/jieba_supplement.tsv"
WINDOWS_OUTPUT = ROOT / "resources/dictionary/focus_shared.dict.yaml"


def read_entries() -> list[tuple[str, str, int]]:
    entries = []
    seen = set()
    source_lines = SOURCE.read_text(encoding="utf-8-sig").splitlines()
    source_lines += SUPPLEMENT.read_text(encoding="utf-8-sig").splitlines()
    for number, line in enumerate(source_lines, 1):
        if not line or line.startswith("#"):
            continue
        fields = line.split("\t")
        if len(fields) != 3:
            raise ValueError(f"line {number}: expected word, pinyin, weight")
        word, pinyin, weight = fields
        if not word or not re.fullmatch(r"[a-z]+(?: [a-z]+)*", pinyin):
            raise ValueError(f"line {number}: invalid word or pinyin")
        if not weight.isdecimal() or int(weight) < 1:
            raise ValueError(f"line {number}: invalid weight")
        key = (word, pinyin)
        if key in seen:
            raise ValueError(f"line {number}: duplicate entry")
        seen.add(key)
        entries.append((word, pinyin, int(weight)))
    if not entries:
        raise ValueError("shared dictionary is empty")
    return entries


def render(name: str, entries: list[tuple[str, str, int]], digest: str) -> str:
    header = (
        "# Generated from FocusInput-Core/data/{shared_words,jieba_supplement}.tsv.\n"
        "# Includes Jieba MIT data; see LICENSE-jieba.txt.\n"
        f"# Source SHA-256: {digest}\n"
        "---\n"
        f"name: {name}\nversion: 1\nsort: by_weight\n...\n"
    )
    return header + "".join(f"{word}\t{pinyin}\t{weight}\n" for word, pinyin, weight in entries)


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--android-root", type=Path, required=True)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()

    android_output = args.android_root / "app/src/main/assets/ime/shared_pinyin.dict.yaml"
    if not android_output.parent.is_dir():
        raise FileNotFoundError(android_output.parent)
    entries = read_entries()
    digest = hashlib.sha256(SOURCE.read_bytes() + SUPPLEMENT.read_bytes()).hexdigest()
    outputs = {
        WINDOWS_OUTPUT: render("focus_shared", entries, digest),
        android_output: render("zhu_shared_pinyin", entries, digest),
    }
    for path, content in outputs.items():
        if args.check:
            if not path.is_file() or path.read_text(encoding="utf-8") != content:
                raise ValueError(f"out of date: {path}")
        else:
            path.write_text(content, encoding="utf-8", newline="\n")
        print(f"{'checked' if args.check else 'wrote'} {path}")


if __name__ == "__main__":
    main()
