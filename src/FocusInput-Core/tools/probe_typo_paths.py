"""Offline comparison of literal and one-edit pinyin paths; not production code."""

from collections import Counter
import csv
import random
from pathlib import Path
from time import perf_counter

from probe_tatoeba_ngrams import decode, dictionary

ROOT = Path(__file__).resolve().parents[1]
MODEL = ROOT / ".." / "Zhu-IME" / "app" / "src" / "main" / "assets" / "ime" / "context-trigrams.tsv"
EDIT_COST = {"literal": 0.0, "transpose": 5.0, "neighbor": 5.0}
CORPUS = ROOT / "build" / "covost_v2.en_zh-CN.tsv"


def variants(code: str):
    yield code, "literal", None
    for i in range(len(code) - 1):
        if code[i] != code[i + 1]:
            yield code[:i] + code[i + 1] + code[i] + code[i + 2:], "transpose", (i, i + 2)
    for i, char in enumerate(code):
        for row in ("qwertyuiop", "asdfghjkl", "zxcvbnm"):
            if char not in row:
                continue
            pos = row.index(char)
            for neighbor in (pos - 1, pos + 1):
                if 0 <= neighbor < len(row):
                    yield code[:i] + row[neighbor] + code[i + 1:], "neighbor", (i, i + 1)


def rank(code, index, counts, costs=EDIT_COST):
    candidates = {}
    for spelling, kind, span in variants(code):
        for word, score in decode(spelling, index, counts)[:1]:
            candidate = (score - costs[kind], word, kind, spelling, span)
            if word not in candidates or candidate[0] > candidates[word][0]:
                candidates[word] = candidate
    return sorted(candidates.values(), key=lambda item: item[0], reverse=True)


def main():
    counts = Counter()
    with MODEL.open(encoding="utf-8") as source:
        for line in source:
            fields = line.rstrip("\n").split("\t")
            if len(fields) == 2 and fields[1].isdigit():
                counts[fields[0]] = int(fields[1])
    index = dictionary()
    for code in ("youmeiyuo", "youmeiyou", "paokeyibian", "paoleyibian"):
        started = perf_counter()
        ranked = rank(code, index, counts)
        print(code, f"ms={(perf_counter() - started) * 1000:.1f}")
        for score, word, kind, spelling, span in ranked[:5]:
            print(f"  {word} {score:.2f} {kind} {spelling} input_span={span}")

    readings = {}
    for code, entries in index.items():
        for word, _ in entries:
            if len(word) == 1 and code.isascii() and code.isalpha():
                readings.setdefault(word, set()).add(code)
    partitions = {name: set() for name in ("train", "dev", "test")}
    with CORPUS.open(encoding="utf-8", newline="") as source:
        for row in csv.DictReader(source, delimiter="\t"):
            if row["split"] in partitions:
                partitions[row["split"]].add(row["translation"].strip())
    def collect(sentences, seed):
        pool = []
        for sentence in sorted(sentences):
            word = sentence.strip("。！？!?. ")
            if 4 <= len(word) <= 8 and all(len(readings.get(ch, ())) == 1 for ch in word):
                pool.append(("".join(next(iter(readings[ch])) for ch in word), word))
        rng = random.Random(seed)
        sample = rng.sample(pool, min(100, len(pool)))
        rows = []
        for code, expected in sample:
            inputs = {"literal": code}
            for kind in ("transpose", "neighbor"):
                errors = [v for v, k, _ in variants(code) if k == kind]
                if errors:
                    inputs[kind] = rng.choice(errors)
            for kind, typed in inputs.items():
                raw = []
                for spelling, correction, _ in variants(typed):
                    paths = decode(spelling, index, counts)
                    if paths:
                        raw.append((paths[0][1], paths[0][0], correction))
                rows.append((kind, expected, raw))
        return len(pool), rows

    def measure(rows, costs):
        totals = Counter()
        for kind, expected, paths in rows:
            literal = next((p for p in paths if p[2] == "literal"), None)
            best = max(paths, key=lambda p: p[0] - costs[p[2]], default=None)
            totals[kind + "_tested"] += 1
            totals[kind + "_correct"] += bool(best and best[1] == expected)
            if kind == "literal":
                totals["baseline_correct"] += bool(literal and literal[1] == expected)
                totals["regressions"] += bool(literal and literal[1] == expected and best and best[1] != expected)
        return totals

    dev_pool, dev = collect(partitions["dev"] - partitions["train"], 20261029)
    choices = []
    for transpose in (4, 6, 8, 10):
        for neighbor in (4, 6, 8, 10):
            costs = {"literal": 0, "transpose": transpose, "neighbor": neighbor}
            result = measure(dev, costs)
            choices.append((result["regressions"], -(result["transpose_correct"] + result["neighbor_correct"]), transpose, neighbor))
    _, _, transpose, neighbor = min(choices)
    costs = {"literal": 0, "transpose": transpose, "neighbor": neighbor}
    test_pool, test = collect(partitions["test"] - partitions["train"] - partitions["dev"], 20261030)
    print(f"chosen_costs={costs} dev_pool={dev_pool} dev={dict(measure(dev, costs))}")
    print(f"test_pool={test_pool} test={dict(measure(test, costs))}")


if __name__ == "__main__":
    main()
