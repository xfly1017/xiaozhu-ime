"""Offline Windows probe of Zhu-IME's letter-pinyin candidate rules.

This intentionally does not enter the TSF key path. It lets us compare the
mobile algorithm against librime before changing the installed input method.
"""

from __future__ import annotations

import argparse
import math
import time
from dataclasses import dataclass
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
DICTIONARIES = (
    ROOT / "resources/dictionary/focus_aosp.dict.yaml",
    ROOT / "resources/dictionary/focus_general.dict.yaml",
    ROOT / "resources/dictionary/focus_shared.dict.yaml",
)


@dataclass(frozen=True)
class Entry:
    word: str
    pinyin: str
    compact: str
    weight: int

    @property
    def syllables(self) -> tuple[str, ...]:
        return tuple(self.pinyin.split())


def load_entries(paths: tuple[Path, ...] = DICTIONARIES) -> list[Entry]:
    entries: list[Entry] = []
    for path in paths:
        in_body = False
        with path.open(encoding="utf-8") as source:
            for line in source:
                line = line.strip()
                if not in_body:
                    in_body = line == "..."
                    continue
                parts = line.split("\t")
                if len(parts) < 2 or not parts[0] or not parts[1]:
                    continue
                pinyin = parts[1].strip()
                compact = "".join(ch for ch in pinyin.lower() if "a" <= ch <= "z")
                if compact:
                    try:
                        weight = int(parts[2]) if len(parts) > 2 else 0
                    except ValueError:
                        weight = 0
                    entries.append(Entry(parts[0].strip(), pinyin, compact, weight))
    if not entries:
        raise ValueError("empty dictionary")
    return entries


def abbreviation_count(raw: str, syllables: tuple[str, ...]) -> int | None:
    """Port of PinyinDictionary.abbreviationCount for undelimited letters."""
    current: dict[int, int] = {0: 0}
    for syllable in syllables:
        following: dict[int, int] = {}
        for offset, shortened in current.items():
            lengths = {1, len(syllable)}
            if syllable.startswith(("zh", "ch", "sh")):
                lengths.add(2)
            for length in lengths:
                end = offset + length
                if end > len(raw) or raw[offset:end] != syllable[:length]:
                    continue
                count = shortened + (length < len(syllable))
                following[end] = min(following.get(end, count), count)
        current = following
        if not current:
            return None
    return current.get(len(raw))


class MobileCandidateProbe:
    def __init__(self, entries: list[Entry]):
        self.entries = entries
        self.by_compact: dict[str, list[Entry]] = {}
        self.abbreviations: list[Entry] = []
        self.syllables: set[str] = set()
        for entry in entries:
            self.by_compact.setdefault(entry.compact, []).append(entry)
            parts = entry.syllables
            if len(parts) == 1:
                self.syllables.add(parts[0])
            if 2 <= len(parts) <= 6:
                self.abbreviations.append(entry)
        self.selected: dict[str, int] = {}

    def select(self, word: str) -> None:
        self.selected[word] = min(20, self.selected.get(word, 0) + 1)

    def candidates(self, raw: str, limit: int = 48) -> list[str]:
        if not raw or any(ch < "a" or ch > "z" for ch in raw):
            return []
        result: dict[str, None] = {}

        # Android: exact full spelling precedes abbreviated matches, followed
        # by unfinished full-spelling matches and selectable word prefixes.
        exact = sorted(self.by_compact.get(raw, ()), key=lambda e: -e.weight)
        for entry in exact:
            result.setdefault(entry.word, None)

        scored: list[tuple[int, float, Entry]] = []
        for entry in self.abbreviations:
            parts = entry.syllables
            if raw[0] != parts[0][0] or not len(parts) <= len(raw) <= len(entry.compact):
                continue
            short_count = abbreviation_count(raw, parts)
            if short_count is None or short_count == 0:
                continue
            score = math.log(max(1, entry.weight)) + min(8, self.selected.get(entry.word, 0))
            scored.append((short_count, -score, entry))
        if len(raw) == 2:
            scored.sort(key=lambda item: item[1])
        else:
            scored.sort(key=lambda item: (item[0], item[1]))
        for _, _, entry in scored[:limit]:
            result.setdefault(entry.word, None)

        prefix = (entry for entry in self.entries if entry.compact.startswith(raw) and entry.compact != raw)
        for entry in sorted(prefix, key=lambda e: -e.weight)[:limit]:
            result.setdefault(entry.word, None)

        if len(result) < limit:
            first = max((syllable for syllable in self.syllables if raw.startswith(syllable)),
                        key=len, default="")
            if first and len(first) < len(raw):
                for entry in sorted(self.by_compact.get(first, ()), key=lambda e: -e.weight)[:32]:
                    result.setdefault(entry.word, None)
        return list(result)[:limit]


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("codes", nargs="*", default=["nihao", "gg", "gangg", "zhg", "nizaishimeya"])
    parser.add_argument("--select", help="word to select before the second pass")
    parser.add_argument("--repeat", type=int, default=4)
    args = parser.parse_args()
    started = time.perf_counter()
    probe = MobileCandidateProbe(load_entries())
    print(f"load_ms={(time.perf_counter() - started) * 1000:.1f}")
    for code in args.codes:
        began = time.perf_counter()
        before = probe.candidates(code)
        elapsed = (time.perf_counter() - began) * 1000
        print(f"{code}: {before[:10]}  query_ms={elapsed:.1f}")
        if args.select:
            for _ in range(max(0, args.repeat)):
                probe.select(args.select)
            after = probe.candidates(code)
            print(f"  after selecting {args.select!r} {args.repeat} times: {after[:10]}")


if __name__ == "__main__":
    main()
