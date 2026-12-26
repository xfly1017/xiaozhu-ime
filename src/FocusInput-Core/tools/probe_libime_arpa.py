"""Inspect word probabilities and ARPA backoff without loading the full model."""

from pathlib import Path

MODEL = Path(__file__).resolve().parents[1] / "build" / "lm_sc.arpa"
PAIRS = [("你", "现在"), ("尼", "西安"), ("可以", "的"), ("可以", "得"),
         ("完全", "没有"), ("万全", "没有"), ("刚刚", "中国")]


def main() -> None:
    words = {word for pair in PAIRS for word in pair}
    wanted = {" ".join(pair) for pair in PAIRS}
    unigram = {}
    bigram = {}
    section = 0
    with MODEL.open(encoding="utf-8") as source:
        for line in source:
            if line.startswith("\\1-grams:"):
                section = 1
                continue
            if line.startswith("\\2-grams:"):
                section = 2
                continue
            if line.startswith("\\3-grams:"):
                break
            if section not in (1, 2):
                continue
            fields = line.strip().split("\t")
            if len(fields) < 2:
                continue
            if section == 1 and fields[1] in words:
                unigram[fields[1]] = (float(fields[0]), float(fields[2]) if len(fields) > 2 else 0.0)
            elif section == 2 and fields[1] in wanted:
                bigram[fields[1]] = float(fields[0])
    for left, right in PAIRS:
        key = f"{left} {right}"
        direct = bigram.get(key)
        fallback = unigram.get(left, (None, 0.0))[1] + unigram.get(right, (-99.0, 0.0))[0]
        print(key.encode("unicode_escape").decode(),
              f"log10p={direct if direct is not None else fallback:.4f}",
              "direct" if direct is not None else "backoff")


if __name__ == "__main__":
    main()
