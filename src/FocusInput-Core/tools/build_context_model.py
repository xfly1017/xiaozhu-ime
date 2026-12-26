"""Build experimental character trigrams from the CC0 CoVoST training split."""
import csv
import re
from collections import Counter
from pathlib import Path

root = Path(__file__).resolve().parents[1]
sentences = set()
with (root / "build/covost_v2.en_zh-CN.tsv").open(encoding="utf-8", newline="") as source:
    for row in csv.DictReader(source, delimiter="\t"):
        if row["split"] == "train":
            sentences.add(row["translation"].strip())
counts = Counter()
for sentence in sentences:
    for run in re.findall(r"[\u4e00-\u9fff]+", sentence):
        counts.update(run[i:i + 3] for i in range(len(run) - 2))
target = root / "build/context-trigrams.tsv"
with target.open("w", encoding="utf-8", newline="\n") as out:
    for gram, count in sorted(counts.items()):
        if count >= 2:
            out.write(f"{gram}\t{count}\n")
print(f"sentences={len(sentences)} entries={sum(c >= 2 for c in counts.values())} bytes={target.stat().st_size}")
