"""Generate cold-start T9 and continuous-pinyin previews from shipped dictionaries."""

from collections import defaultdict
from itertools import product
from math import log
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
ASSETS = ROOT / "app/src/main/assets/ime"
T9 = "22233344455566677778889999"


def entries():
    for name in ("aosp_pinyin.dict.yaml", "general_pinyin.dict.yaml", "shared_pinyin.dict.yaml"):
        body = False
        for line in (ASSETS / name).read_text(encoding="utf-8").splitlines():
            if not body:
                body = line.strip() == "..."
                continue
            parts = line.strip().split("\t")
            if len(parts) < 2:
                continue
            pinyin = parts[1].strip()
            compact = "".join(ch for ch in pinyin.lower() if "a" <= ch <= "z")
            if not compact:
                continue
            code = "".join(T9[ord(ch) - ord("a")] for ch in compact)
            weight = int(parts[2]) if len(parts) > 2 and parts[2].isdigit() else 0
            yield code, pinyin, compact, weight, parts[0]


exact = defaultdict(list)
syllable_readings = {}
prefix = {}
candidate_prefix = defaultdict(list)
for item in entries():
    for syllable in item[1].split():
        if not syllable.isascii() or not syllable.isalpha():
            continue
        syllable_code = "".join(T9[ord(ch) - ord("a")] for ch in syllable.lower())
        key = (syllable_code, syllable.lower())
        syllable_readings[key] = max(syllable_readings.get(key, 0), item[3])
    code = item[0]
    exact[code].append(item)
    for length in range(1, min(len(code), 4) + 1):
        key = code[:length]
        if key not in prefix or item[3] > prefix[key][3]:
            prefix[key] = item
        if length <= 3:
            candidate_prefix[key].append(item)


with (ASSETS / "t9_syllable_preview.tsv").open("w", encoding="utf-8", newline="\n") as output:
    for (code, reading), weight in sorted(syllable_readings.items()):
        output.write(f"{code}\t{reading}\t{weight}\n")


def best_complete(code):
    scores = [float("-inf")] * (len(code) + 1)
    chosen = [None] * len(code)
    scores[-1] = 0.0
    for start in range(len(code) - 1, -1, -1):
        for end in range(start + 1, len(code) + 1):
            if scores[end] == float("-inf"):
                continue
            options = exact.get(code[start:end], ())
            if not options:
                continue
            item = max(options, key=lambda value: value[3])
            score = log(max(item[3], 1)) - 25 + 3 * item[1].count(" ") + scores[end]
            if score > scores[start]:
                scores[start], chosen[start] = score, item
    if chosen[0] is None:
        return None
    result = []
    offset = 0
    while offset < len(code):
        item = chosen[offset]
        if item is None:
            return None
        result.append(item[1])
        offset += len(item[0])
    return " ".join(result)


def preview(code):
    if len(code) >= 4:
        complete = best_complete(code)
        if complete is not None:
            return complete
    matched = max(exact[code], key=lambda value: value[3]) if exact[code] else prefix.get(code)
    consumed = len(code)
    if matched is None:
        for length in range(len(code) - 1, 0, -1):
            if exact[code[:length]]:
                matched = max(exact[code[:length]], key=lambda value: value[3])
                consumed = length
                break
    if matched is None:
        return "".join(preview(ch)[:1] or "adgjmptw"[ord(ch) - ord("2")] for ch in code)
    visible = []
    letters = 0
    for ch in matched[1]:
        if letters >= consumed:
            break
        if "a" <= ch <= "z":
            letters += 1
        visible.append(ch)
    first = "".join(visible).rstrip()
    if consumed == len(code):
        return first
    return (first + " " + preview(code[consumed:])).strip()


with (ASSETS / "t9_preview.tsv").open("w", encoding="utf-8", newline="\n") as output:
    for length in range(1, 5):
        for digits in product("23456789", repeat=length):
            code = "".join(digits)
            output.write(f"{code}\t{preview(code)}\n")

# Long common codes need real candidates before the full dictionary is ready.
common_t9 = defaultdict(list)
for item in sorted(entries(), key=lambda value: -value[3])[:6000]:
    for length in range(4, min(len(item[0]), 8) + 1):
        common_t9[item[0][:length]].append(item)

with (ASSETS / "t9_candidate_preview.tsv").open("w", encoding="utf-8", newline="\n") as output:
    for length in range(1, 4):
        for digits in product("23456789", repeat=length):
            code = "".join(digits)
            ranked = sorted(exact[code], key=lambda item: -item[3])
            ranked += sorted(
                (item for item in candidate_prefix[code] if len(item[0]) > length),
                key=lambda item: -item[3],
            )[:32]
            words = list(dict.fromkeys(item[4] for item in ranked))[:8]
            if words:
                output.write(f"{code}\t{' '.join(words)}\n")
    for code, items in sorted(common_t9.items()):
        ranked = sorted(items, key=lambda item: (len(item[0]) != len(code), -item[3]))
        words = list(dict.fromkeys(item[4] for item in ranked))[:8]
        output.write(f"{code}\t{' '.join(words)}\n")

# A small preview for common continuous pinyin while the full dictionary is prepared.
letter_exact = defaultdict(list)
letter_prefix = defaultdict(list)
for item in sorted(entries(), key=lambda value: -value[3])[:6000]:
    code = item[2]
    for length in range(1, min(len(code), 8) + 1):
        (letter_exact if length == len(code) else letter_prefix)[code[:length]].append(item)

with (ASSETS / "pinyin_candidate_preview.tsv").open("w", encoding="utf-8", newline="\n") as output:
    for code in sorted(letter_exact.keys() | letter_prefix.keys()):
        words = list(dict.fromkeys(
            item[4] for item in letter_exact[code] + letter_prefix[code]
        ))[:8]
        if words:
            output.write(f"{code}\t{' '.join(words)}\n")
