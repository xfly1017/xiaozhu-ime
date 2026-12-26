"""Evaluate a small, attributed Mandarin character n-gram corpus offline."""

import bz2
import math
import random
import subprocess
import time
from collections import Counter
from pathlib import Path
from urllib.request import urlopen

URL = "https://downloads.tatoeba.org/exports/per_language/cmn/cmn_sentences.tsv.bz2"
CACHE = Path(__file__).resolve().parents[1] / "build" / "cmn_sentences.tsv.bz2"
PROBE = Path(__file__).resolve().parents[1] / "build" / "Release" / "focus_core_probe.exe"
DICTIONARY = Path.home() / "AppData" / "Local" / "FocusInput" / "app" / "resources" / "share"
CASES = {
    "nixianzai": "你现在",
    "keyide": "可以的",
    "wanquanmeiyou": "完全没有",
    "ganggangzhongguo": None,
}


def probe() -> dict[str, list[str]]:
    command = [str(PROBE), *(str(DICTIONARY / name) for name in (
        "focus_aosp.dict.yaml", "focus_general.dict.yaml", "focus_shared.dict.yaml")),
        *CASES]
    result = subprocess.run(command, check=True, capture_output=True, encoding="utf-8")
    return {code: line.split("\t")[1:] for code, line in zip(CASES, result.stdout.splitlines())}


def dictionary() -> dict[str, list[tuple[str, int]]]:
    index: dict[str, list[tuple[str, int]]] = {}
    for name in ("focus_aosp.dict.yaml", "focus_general.dict.yaml", "focus_shared.dict.yaml"):
        with (DICTIONARY / name).open(encoding="utf-8") as source:
            for line in source:
                fields = line.rstrip("\n").split("\t")
                if len(fields) < 3:
                    continue
                try:
                    weight = int(fields[2])
                except ValueError:
                    continue
                index.setdefault(fields[1].replace(" ", ""), []).append((fields[0], weight))
    for entries in index.values():
        entries.sort(key=lambda item: item[1], reverse=True)
    return index


def heldout(index: dict[str, list[tuple[str, int]]], counts: Counter) -> None:
    pool = [(code, word) for code, entries in index.items() for word, weight in entries
            if weight >= 10000 and 3 <= len(word) <= 5 and
            all("\u4e00" <= char <= "\u9fff" for char in word)]
    sample = random.Random(20261028).sample(pool, min(100, len(pool)))
    recovered = 0
    accepted = 0
    generated = 0
    unfiltered_top1 = 0
    without_context_top1 = 0
    misses = []
    for code, expected in sample:
        original = index[code]
        index[code] = [(word, weight) for word, weight in original if word != expected]
        result = decode(code, index, counts)
        baseline = decode(code, index, Counter())
        index[code] = original
        if any(word == expected for word, _ in result):
            generated += 1
        if result and result[0][0] == expected:
            unfiltered_top1 += 1
        if baseline and baseline[0][0] == expected:
            without_context_top1 += 1
        if result and result[0][1] > 0:
            accepted += 1
            if result[0][0] == expected:
                recovered += 1
            elif len(misses) < 5:
                misses.append((code, expected, result[0]))
    print(f"heldout={len(sample)} generated_top8={generated} "
          f"unfiltered_top1={unfiltered_top1} no_context_top1={without_context_top1} "
          f"accepted={accepted} recovered_top1={recovered}")
    for code, expected, (actual, score) in misses:
        print("  miss", code, expected.encode("unicode_escape").decode(),
              actual.encode("unicode_escape").decode(), f"score={score:.2f}")


def decode(code: str, index: dict[str, list[tuple[str, int]]], counts: Counter,
           context: str = "") -> list[tuple[str, float]]:
    paths: list[list[tuple[str, float]]] = [[] for _ in range(len(code) + 1)]
    paths[0] = [(context, 0.0)]
    for start in range(len(code)):
        for word, score in paths[start]:
            for end in range(start + 1, min(len(code), start + 24) + 1):
                for next_word, weight in index.get(code[start:end], [])[:8]:
                    joined = word + next_word
                    crossing = (word[-2:] + next_word[:2]) if word else ""
                    grams = (crossing[i:i + 3] for i in range(len(crossing) - 2))
                    evidence = sum(math.log1p(counts[gram]) for gram in grams)
                    next_score = score + math.log1p(weight) - 20 + 2 * evidence
                    paths[end].append((joined, next_score))
        for end in range(start + 1, min(len(code), start + 24) + 1):
            paths[end].sort(key=lambda item: item[1], reverse=True)
            unique = {}
            for word, score in paths[end]:
                if word not in unique:
                    unique[word] = score
                if len(unique) == 64:
                    break
            paths[end] = list(unique.items())
    best: dict[str, float] = {}
    for word, score in paths[-1]:
        word = word[len(context):]
        best[word] = max(score, best.get(word, float("-inf")))
    return sorted(best.items(), key=lambda item: item[1], reverse=True)[:8]


def main() -> None:
    CACHE.parent.mkdir(parents=True, exist_ok=True)
    if not CACHE.exists():
        with urlopen(URL, timeout=30) as response, CACHE.open("wb") as target:
            while chunk := response.read(65536):
                target.write(chunk)
    counts = Counter()
    sentences = 0
    with bz2.open(CACHE, "rt", encoding="utf-8") as source:
        for line in source:
            fields = line.rstrip("\n").split("\t", 2)
            if len(fields) < 3:
                continue
            text = fields[2]
            chars = [char for char in text if "\u4e00" <= char <= "\u9fff"]
            sentences += 1
            for width in (2, 3):
                counts.update("".join(chars[i:i + width]) for i in range(len(chars) - width + 1))
    print(f"sentences={sentences} ngrams={len(counts)} bytes={CACHE.stat().st_size}")
    for minimum in (2, 3, 5, 10):
        print(f"count_at_least_{minimum}={sum(value >= minimum for value in counts.values())}")
    for phrase in ("你现在", "尼西安在", "可以的", "可以得", "完全没有", "万全没有", "刚刚中国"):
        trigrams = [phrase[i:i + 3] for i in range(len(phrase) - 2)]
        score = sum(math.log1p(counts[gram]) for gram in trigrams)
        print(phrase, f"score={score:.2f}", " ".join(f"{gram}:{counts[gram]}" for gram in trigrams))
    lexicon = dictionary()
    for code, candidates in probe().items():
        expected = CASES[code]
        ranked = sorted(candidates, key=lambda word: sum(
            math.log1p(counts[word[i:i + 3]]) for i in range(len(word) - 2)), reverse=True)
        print(f"case={code} expected_in_top10={expected in candidates if expected else 'n/a'}")
        for word in ranked[:5]:
            score = sum(math.log1p(counts[word[i:i + 3]]) for i in range(len(word) - 2))
            print(f"  {word} score={score:.2f}")
        began = time.perf_counter()
        decoded = decode(code, lexicon, counts)
        elapsed_ms = (time.perf_counter() - began) * 1000
        print(f"  decode_ms={elapsed_ms:.2f} accepted={sum(score > 0 for _, score in decoded)}")
        for word, score in decoded[:5]:
            print(f"  decoded={word.encode('unicode_escape').decode()} score={score:.2f}")
    heldout(lexicon, counts)


if __name__ == "__main__":
    main()
