#!/usr/bin/env python3
"""Convert the Android general supplement into a Rime import table."""

import argparse
from pathlib import Path


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()

    lines = args.source.read_text(encoding="utf-8-sig").splitlines()
    if "..." not in lines:
        raise ValueError("source dictionary has no body marker")
    body = lines[lines.index("...") + 1 :]
    entries = []
    for line in body:
        fields = line.split("\t")
        if len(fields) < 3:
            continue
        word, code, weight = fields[:3]
        if not word or not code or not weight.isdecimal():
            continue
        entries.append(f"{word}\t{code.replace('ü', 'v')}\t{weight}")
    if not entries:
        raise ValueError("source dictionary has no usable entries")

    output = (
        "# Jieba general lexicon at 67fa2e36; MIT. Pinyin by pypinyin 0.55.0.\n"
        "# Converted from Zhu-IME general_pinyin.dict.yaml; see LICENSE-jieba.txt.\n"
        "---\nname: focus_general\nversion: 1\nsort: by_weight\n...\n"
        + "\n".join(entries)
        + "\n"
    )
    args.output.write_text(output, encoding="utf-8", newline="\n")
    print(f"wrote {len(entries)} entries to {args.output}")


if __name__ == "__main__":
    main()
