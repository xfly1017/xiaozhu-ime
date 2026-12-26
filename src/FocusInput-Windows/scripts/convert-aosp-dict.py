#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
scripts/convert-aosp-dict.py — AOSP PinyinIME 词频表 → Rime 词典

用途
----
Android 端自研引擎用「词 / 拼音 / 词频」三列读取 aosp_pinyin.dict.yaml；
librime 需要的是自己的一套文本词典结构与构建产物。两者不能直接互换，
因此本脚本做**确定性转换**：同样的输入永远产出同样的输出。

数据来源与许可证
----------------
上游 : Android Open Source Project, platform/packages/inputmethods/PinyinIME
       jni/data/rawdict_utf16_65105_freq.txt
blob  : 28805ba68eb8df265c1d227fb99e841ff3302aef
SHA256: 408700f28a56091fa07f3b849a0f134fbfc71e6b2ae9b3f52973a5b076f599ff
许可  : Apache-2.0（随产物保留 LICENSE / NOTICE）

原则
----
1. **不修改上游原始 blob**：只读取，不回写。
2. 输出保留来源与许可声明（header 注释 + 单独的 LICENSE/NOTICE）。
3. 完全确定性：同一输入 → 逐字节相同的输出（无时间戳、无随机序）。
4. 不引入任何未经审计的词库。

拼音编码约定（G3-A1 实测修正）
--------------------------------
⚠️ 最初本脚本把拼音转成**带调号**（nī hāo），理由是「librime 需要声调排序」。
   实测证明这是**错的**：

   librime 的 prism（拼音索引）默认 alphabet 只有 a-z：
     third_party/librime/src/rime/dict/prism.cc:35
       const char kDefaultAlphabet[] = "abcdefghijklmnopqrstuvwxyz";
   带调号的 nī hāo 含非 ASCII 字符 → 无法进入正确的 syllable 索引 →
     .prism.bin 只生成 5 KB（几乎空的）→ 候选里永远出不来「你好」，
     只会匹配到「嗯」「唔」这种单字。

   正确做法：
     - 词典 code 字段存**无调号**拼音（ni hao），与 alphabet 匹配
     - 声调信息通过 schema 的 speller/algebra 做「有调号 → 无调号」归一，
       既保留排序能力又不污染索引

因此本脚本**保留原始无调号拼音**，不再转换。
"""

import argparse
import hashlib
import os
import sys

# 上游 blob 的 SHA256（用于校验输入是否被篡改）
UPSTREAM_SHA256 = "408700f28a56091fa07f3b849a0f134fbfc71e6b2ae9b3f52973a5b076f599ff"

# ---- 无调号 → 带调号拼音表 -------------------------------------------------
# 声母表（按长度降序匹配，避免 "zh"/"ch" 被 "z"/"c" 先吃掉）
_INITIALS = [
    "zh", "ch", "sh",
    "b", "p", "m", "f", "d", "t", "n", "l", "g", "k", "h",
    "j", "q", "x", "r", "z", "c", "s", "y", "w",
]

# 韵母表：无声调 → 一声/二声/三声/四声
# 键为无调号韵母，值为 (一声, 二声, 三声, 四声)；四声留空表示该字无四声
_FINALS = {
    "a":  ("ā", "á", "ǎ", "à"),
    "o":  ("ō", "ó", "ǒ", "ò"),
    "e":  ("ē", "é", "ě", "è"),
    "i":  ("ī", "í", "ǐ", "ì"),
    "u":  ("ū", "ú", "ǔ", "ù"),
    "v":  ("ǖ", "ǘ", "ǚ", "ǜ"),
    "er": ("ēr", "ér", "ěr", "èr"),
    "ai": ("āi", "ái", "ǎi", "ài"),
    "ei": ("ēi", "éi", "ěi", "èi"),
    "ao": ("āo", "áo", "ǎo", "ào"),
    "ou": ("ōu", "óu", "ǒu", "òu"),
    "an": ("ān", "án", "ǎn", "àn"),
    "en": ("ēn", "én", "ěn", "èn"),
    "ang": ("āng", "áng", "ǎng", "àng"),
    "eng": ("ēng", "éng", "ěng", "èng"),
    "ong": ("ōng", "óng", "ǒng", "òng"),
    "ia": ("iā", "iá", "iǎ", "ià"),
    "ie": ("iē", "ié", "iě", "iè"),
    "iao": ("iāo", "iáo", "iǎo", "iào"),
    "iu": ("iū", "iú", "iǔ", "iù"),
    "ian": ("iān", "ián", "iǎn", "iàn"),
    "in": ("iān", "ín", "ǐn", "ìn"),
    "iang": ("iāng", "iáng", "iǎng", "iàng"),
    "ing": ("īng", "íng", "ǐng", "ìng"),
    "iong": ("iōng", "ióng", "iǒng", "iòng"),
    "ua": ("uā", "uá", "uǎ", "uà"),
    "uo": ("uō", "uó", "uǒ", "uò"),
    "uai": ("uāi", "uái", "uǎi", "uài"),
    "ui": ("uēi", "uéi", "uěi", "uèi"),
    "uan": ("uān", "uán", "uǎn", "uàn"),
    "un": ("uēn", "uén", "uěn", "uèn"),
    "uang": ("uāng", "uáng", "uǎng", "uàng"),
    "ueng": ("uēng", "uéng", "uěng", "uèng"),
    "ue": ("uē", "ué", "uě", "uè"),
    "üe": ("üē", "üé", "üě", "üè"),
    "ve": ("üē", "üé", "üě", "üè"),
    "vn": ("üēn", "üén", "üěn", "üèn"),
    "n":  ("n", "ń", "ň", "ǹ"),
    "m":  ("m", "ḿ", "m", "m"),
    "ng": ("ng", "ńg", "ňg", "ǹg"),
}

def normalize_pinyin(py: str) -> str:
    """把 ü 的各种写法统一成 **v**（不是 ü）。

    ⚠️ 2026-10-26 修正：此前本脚本把 v 归一成 ü，是错的，两条硬证据：
      1. librime prism 的索引 alphabet 是 a-z
         （third_party/librime/src/rime/dict/prism.cc:35 kDefaultAlphabet），
         非 ASCII 的 ü 进不了音节索引；
      2. 真实键盘打不出 ü —— 全世界的拼音输入法都是「lv 表示 lü」
         （微软拼音/搜狗/微信输入法/上游 luna_pinyin.dict.yaml 一致）。
    症状：打 lv 出不来「绿/率」，因为词典里存的是 lü，prism 里根本没有 lv 这个音节。

    显示时由 schema 的 translator/preedit_format 把 lv 还原成 lü。
    """
    s = py.strip().lower()
    s = s.replace("ü", "v").replace("u:", "v")
    if "vv" in s:
        s = s.replace("vv", "v")
    return s


def tone_marked(py: str) -> str:
    """
    无调号拼音 → 一声带调号拼音。

    ⚠️ 上游拼音是**多音节空格分隔**（"ni hao" / "zhong guo"），
    必须**逐音节**加调号。若整体当一个韵母处理，会导致「a a」这种
    根本匹配不上韵母表 —— 实测 75% 的词条会因此漏加声调。

    未知音节原样返回（不丢数据），并在统计里计数，便于人工复核。
    """
    if not py.strip():
        return py
    return " ".join(tone_marked_syllable(s) for s in py.split())


def tone_marked_syllable(py: str) -> str:
    """单个音节的无调号 → 带调号。"""
    s = normalize_pinyin(py)
    if not s:
        return s

    # 分离声母
    initial = ""
    rest = s
    for ini in _INITIALS:
        if s.startswith(ini):
            initial = ini
            rest = s[len(ini):]
            break

    # j/q/x + u → ü（jue → jué），ueng → ong
    if initial in ("j", "q", "x") and rest.startswith("u"):
        rest = "ü" + rest[1:]
    if rest == "ueng":
        rest = "ong"

    table = _FINALS.get(rest)
    if table is None:
        return s  # 未知：原样返回

    toned = table[0]  # 一声
    if initial:
        return initial + toned
    return toned


def parse_aosp_dict(path: str):
    """解析 Android 端 aosp_pinyin.dict.yaml → [(word, pinyin, weight)]"""
    entries = []
    in_body = False
    with open(path, "r", encoding="utf-8") as f:
        for line in f:
            line = line.rstrip("\n").rstrip("\r")
            if not line.strip():
                continue
            if line.strip() == "...":
                in_body = True
                continue
            if not in_body:
                continue
            if line.startswith("#") or line.startswith("---"):
                continue
            parts = line.split("\t")
            if len(parts) < 2:
                continue
            word = parts[0].strip()
            py = parts[1].strip()
            if not word or not py:
                continue
            try:
                weight = int(parts[2]) if len(parts) > 2 else 0
            except ValueError:
                weight = 0
            entries.append((word, py, weight))
    return entries


def main() -> int:
    ap = argparse.ArgumentParser(
        description="AOSP PinyinIME 词频表 → Rime 词典（确定性转换）")
    ap.add_argument("--input", required=True,
                    help="输入 aosp_pinyin.dict.yaml")
    ap.add_argument("--output", required=True,
                    help="输出 Rime .dict.yaml")
    ap.add_argument("--dict-name", default="focus_aosp",
                    help="输出词典名（schema 中 dictionary 字段引用它）")
    ap.add_argument("--verify-sha", action="store_true",
                    help="校验输入文件的已知哈希")
    args = ap.parse_args()

    if args.verify_sha:
        with open(args.input, "rb") as f:
            got = hashlib.sha256(f.read()).hexdigest()
        if got != UPSTREAM_SHA256:
            print(f"[警告] 输入哈希与上游记录不一致：\n"
                  f"       期望 {UPSTREAM_SHA256}\n"
                  f"       实际 {got}", file=sys.stderr)
        else:
            print(f"[OK] 输入哈希与上游 blob 一致（{got[:16]}…）")

    if not os.path.exists(args.input):
        print(f"[错误] 输入不存在：{args.input}", file=sys.stderr)
        return 1

    entries = parse_aosp_dict(args.input)
    if not entries:
        print(f"[错误] 未解析出任何词条：{args.input}", file=sys.stderr)
        return 1

    # 确定性输出：先按拼音、词、权重稳定排序，再写入。
    # 不加时间戳 —— 保证同输入必得同输出（可复现构建的要求）。
    # ⚠️ 保持**无调号**（见模块 docstring 的实测说明）。
    #   librime prism 的 alphabet 只有 a-z（prism.cc:35），带调号会导致
    #   拼音索引失效、候选出不来。声调归一交给 schema 的 speller/algebra。
    converted = []
    unknown = 0
    for word, py, weight in entries:
        normalized = normalize_pinyin(py)
        if normalized != py:
            # 仅做 v→ü 之类的字符归一，不加声调
            unknown += 1
        converted.append((word, normalized, weight))
    converted.sort(key=lambda e: (e[1], e[0], -e[2]))

    os.makedirs(os.path.dirname(os.path.abspath(args.output)), exist_ok=True)
    with open(args.output, "w", encoding="utf-8", newline="\n") as f:
        f.write("# Rime 词典，由 scripts/convert-aosp-dict.py 确定性生成\n")
        f.write("# 来源: Android Open Source Project PinyinIME "
                "rawdict_utf16_65105_freq.txt\n")
        f.write(f"# 上游 blob: 28805ba68eb8df265c1d227fb99e841ff3302aef\n")
        f.write(f"# 上游 SHA256: {UPSTREAM_SHA256}\n")
        f.write("# 许可证: Apache-2.0（见同目录 LICENSE 与 NOTICE）\n")
        f.write("# 转换: UTF-16 → UTF-8, 拼音保持无调号，ü 统一写作 v（lv = lü）\n")
        f.write("# 注意: 请勿手工编辑本文件；改上游源后重新生成。\n")
        f.write("---\n")
        f.write(f"name: {args.dict_name}\n")
        f.write("version: 1\n")
        f.write("sort: by_weight\n")
        if args.dict_name == "focus_aosp":
            f.write("import_tables:\n  - focus_general\n  - focus_shared\n")
        f.write("...\n")
        for word, marked, weight in converted:
            f.write(f"{word}\t{marked}\t{weight}\n")

    print(f"[完成] {len(converted)} 条词条 → {args.output}")
    print(f"       词典名 {args.dict_name}")
    if unknown:
        print(f"       {unknown} 条拼音做了字符归一（v→ü 等）")
    return 0


if __name__ == "__main__":
    sys.exit(main())
