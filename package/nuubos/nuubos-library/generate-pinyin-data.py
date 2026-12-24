#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Generate the game library's pronunciation tables from Unihan_Readings.txt."""
import json
import sys
import unicodedata
from pathlib import Path

# Corrections for familiar words and names whose reading differs from the
# preferred single-character pronunciation.
PHRASES = {
    "中奖": "zhong jiang", "乐园": "le yuan", "音乐": "yin yue",
    "银行": "yin hang", "行业": "hang ye", "行长": "hang zhang",
    "长大": "zhang da", "成长": "cheng zhang", "队长": "dui zhang",
    "重新": "chong xin", "重启": "chong qi", "重生": "chong sheng",
    "重返": "chong fan", "重庆": "chong qing",
    "重装机兵": "chong zhuang ji bing", "重裝機兵": "chong zhuang ji bing",
    "信长之野望": "xin chang zhi ye wang", "信長之野望": "xin chang zhi ye wang",
    "埋汰": "mai tai", "藏身": "cang shen", "宝藏": "bao zang",
    "西藏": "xi zang", "藏族": "zang zu", "单于": "chan yu",
    "朝阳": "chao yang", "朝陽": "chao yang",
    "单人": "dan ren", "单挑": "dan tiao", "强迫": "qiang po",
}

def mandarin_readings(path):
    for line in path.read_text(encoding="utf-8").splitlines():
        if not line.startswith("U+"):
            continue
        code, prop, value = line.split("\t", 2)
        if prop == "kMandarin":
            syllable = unicodedata.normalize("NFD", value.split()[0]).replace("u\u0308", "v")
            letters = "".join(c for c in syllable.lower() if "a" <= c <= "z")
            if letters:
                yield int(code[2:], 16), letters

def generate(path):
    readings = sorted(mandarin_readings(path))
    syllables = sorted({syllable for _, syllable in readings})
    ids = {syllable: index for index, syllable in enumerate(syllables)}
    longest = max(map(len, syllables))
    assert readings and len(syllables) <= 512
    assert all(len(word) == len(value.split()) for word, value in PHRASES.items())
    assert all(len(s) <= longest for value in PHRASES.values() for s in value.split())
    print("/* Generated from Unicode Unihan kMandarin and local phrase readings.")
    print(" * See PINYIN-ATTRIBUTION.txt and PINYIN-LICENSES.txt. */")
    print(f"#define PINYIN_MAX_SYLLABLE {longest}")
    print(f"#define PINYIN_MAX_PHRASE {max(map(len, PHRASES))}")
    print("static const char pinyin_syllables[][PINYIN_MAX_SYLLABLE + 1] = {")
    for syllable in syllables:
        print(f"\t{json.dumps(syllable)},")
    print("};\n/* Each entry encodes codepoint in the top bits and syllable ID in the low nine. */")
    print("static const uint32_t pinyin_characters[] = {")
    values = [f"0x{(cp << 9) | ids[reading]:08x}" for cp, reading in readings]
    for offset in range(0, len(values), 8):
        print("\t" + ", ".join(values[offset:offset + 8]) + ",")
    print("};\nstatic const struct pinyin_phrase pinyin_phrases[] = {")
    for word, value in sorted(PHRASES.items()):
        syllables = value.split()
        full = "".join(syllables)
        initials = "".join(s[0] for s in syllables)
        print(f"\t{{{json.dumps(word, ensure_ascii=False)}, \"{full}\", \"{initials}\"}},")
    print("};")

if __name__ == "__main__":
    generate(Path(sys.argv[1]))
