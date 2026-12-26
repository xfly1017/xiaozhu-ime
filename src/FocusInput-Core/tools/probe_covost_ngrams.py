"""Evaluate CC0 CoVoST Chinese translations with the existing offline decoder."""

import csv
import random
import re
from collections import Counter
from pathlib import Path

from probe_tatoeba_ngrams import CASES, decode, dictionary, heldout

CORPUS = Path(__file__).resolve().parents[1] / "build" / "covost_v2.en_zh-CN.tsv"


def main() -> None:
    partitions = {name: set() for name in ("train", "dev", "test")}
    with CORPUS.open(encoding="utf-8", newline="") as source:
        for row in csv.DictReader(source, delimiter="\t"):
            sentence = row["translation"].strip()
            if row["split"] in partitions:
                partitions[row["split"]].add(sentence)
    training = partitions["train"]
    development = partitions["dev"] - training
    testing = partitions["test"] - training - development
    counts = Counter()
    for sentence in training:
        for run in re.findall(r"[\u4e00-\u9fff]+", sentence):
            for width in (2, 3):
                counts.update(run[i:i + width] for i in range(len(run) - width + 1))
    print(f"training={len(training)} dev={len(development)} test={len(testing)} ngrams={len(counts)}")
    index = dictionary()
    for code in CASES:
        result = decode(code, index, counts)
        if result:
            word, score = result[0]
            margin = score - result[1][1] if len(result) > 1 else float("inf")
            print(code, word.encode("unicode_escape").decode(), f"score={score:.2f} margin={margin:.2f}")
    heldout(index, counts)
    for context, code in (("完全", "meiyou"), ("可以", "de"), ("你", "xianzai")):
        for label, prefix in (("none", ""), ("context", context)):
            result = decode(code, index, counts, prefix)
            print(f"segment={context.encode('unicode_escape').decode()}+{code} {label}",
                  [(word.encode("unicode_escape").decode(), round(score, 2)) for word, score in result[:3]])
    readings = {}
    for code, entries in index.items():
        for word, _ in entries:
            if len(word) == 1 and code.isascii() and code.isalpha():
                readings.setdefault(word, set()).add(code)
    def evaluate(sentences):
        samples = []
        for sentence in sorted(sentences):
            cleaned = sentence.strip("。！？!?. ")
            if 4 <= len(cleaned) <= 8 and all(len(readings.get(ch, ())) == 1 for ch in cleaned):
                samples.append(("".join(next(iter(readings[ch])) for ch in cleaned), cleaned))
        sample = random.Random(20261028).sample(samples, min(200, len(samples)))
        results = []
        for code, expected in sample:
            paths = decode(code, index, counts)
            plain = decode(code, index, Counter())
            results.append((expected, paths, plain))
        return len(samples), results

    dev_pool, dev = evaluate(development)
    thresholds = (1, 2, 3, 5, 7)
    def measure(rows, threshold):
        selected = [(expected, paths) for expected, paths, _ in rows
                    if len(paths) >= 2 and paths[0][1] - paths[1][1] >= threshold]
        return len(selected), sum(paths[0][0] == expected for expected, paths in selected)
    eligible = [(threshold, *measure(dev, threshold)) for threshold in thresholds]
    viable = [item for item in eligible if item[1] >= 10 and item[2] / item[1] >= 0.9]
    chosen = max(viable, key=lambda item: item[1])[0] if viable else None
    test_pool, test = evaluate(testing)
    for name, pool, rows in (("dev", dev_pool, dev), ("test", test_pool, test)):
        top1 = sum(bool(paths and paths[0][0] == expected) for expected, paths, _ in rows)
        top8 = sum(any(word == expected for word, _ in paths) for expected, paths, _ in rows)
        baseline = sum(bool(plain and plain[0][0] == expected) for expected, _, plain in rows)
        print(f"{name}_pool={pool} sample={len(rows)} top8={top8} top1={top1} baseline={baseline}")
        if chosen is not None:
            total, correct = measure(rows, chosen)
            print(f"{name}_margin={chosen} accepted={total} correct={correct}")
    print(f"chosen_margin={chosen} dev_candidates={eligible}")
    plain_correct = contextual_correct = total = improved = worsened = 0
    segment_pool = [cleaned for sentence in sorted(testing)
                    if 4 <= len(cleaned := sentence.strip("。！？!?. ")) <= 8 and
                    all(len(readings.get(ch, ())) == 1 for ch in cleaned)]
    for expected in random.Random(20261028).sample(segment_pool, min(200, len(segment_pool))):
        prefix, suffix = expected[:2], expected[2:]
        suffix_code = "".join(next(iter(readings[ch])) for ch in suffix)
        plain = decode(suffix_code, index, counts)
        contextual = decode(suffix_code, index, counts, prefix)
        total += 1
        plain_ok = bool(plain and plain[0][0] == suffix)
        context_ok = bool(contextual and contextual[0][0] == suffix)
        plain_correct += plain_ok
        contextual_correct += context_ok
        improved += context_ok and not plain_ok
        worsened += plain_ok and not context_ok
    print(f"segment_pool={len(segment_pool)} sample={total} plain_top1={plain_correct} "
          f"context_top1={contextual_correct} improved={improved} worsened={worsened}")


if __name__ == "__main__":
    main()
