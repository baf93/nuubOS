#!/usr/bin/env python3
"""The words under the name at Restart and Power Off ("Restart", "Power Off" in
every language of the console) as dots, in the letters of the motto at start.

    tools/splash-check/words.py          writes splash_words.rs (Home, Quick Menu)
    tools/splash-check/words.py --check  fails if a language has no word, or the files are old
    tools/splash-check/words.py --show [LANG]

Latin, Greek and Cyrillic are put together from LETTERS and MARKS (5x7 as the
motto; g, p, y stay on the line like its "y"). words.txt has whole words for the
other scripts: Chinese, Japanese and Korean from Fusion Pixel 12px (SIL OFL 1.1,
https://github.com/TakWolf/fusion-pixel-font), Thai and Hindi drawn here."""
import pathlib, sys, unicodedata

HERE = pathlib.Path(__file__).resolve().parent
PKG = HERE.parent.parent / "package/nuubos"
LANGS = PKG / "nuubos-localization/src/i18n"
OUT = [PKG / f"{p}/src/src/splash_words.rs" for p in ("nuubui-home", "nuubos-quick-menu")]
KEYS = ("190", "058")

# Rows top to bottom, "/" between rows; 7 rows, or 5 that stand on the line.
LETTERS = {
    "A": " ### /#   #/#   #/#####/#   #/#   #/#   #", "D": "#### /#   #/#   #/#   #/#   #/#   #/#### ",
    "E": "#####/#    /#    /#### /#    /#    /#####", "G": " ####/#    /#    /#  ##/#   #/#   #/ ####",
    "H": "#   #/#   #/#   #/#####/#   #/#   #/#   #", "K": "#   #/#  # /# #  /##   /# #  /#  # /#   #",
    "M": "#   #/## ##/# # #/# # #/#   #/#   #/#   #", "N": "#   #/##  #/##  #/# # #/#  ##/#  ##/#   #",
    "O": " ### /#   #/#   #/#   #/#   #/#   #/ ### ", "P": "#### /#   #/#   #/#### /#    /#    /#    ",
    "R": "#### /#   #/#   #/#### /# #  /#  # /#   #", "S": " ####/#    /#    / ### /    #/    #/#### ",
    "T": "#####/  #  /  #  /  #  /  #  /  #  /  #  ", "U": "#   #/#   #/#   #/#   #/#   #/#   #/ ### ",
    "V": "#   #/#   #/#   #/#   #/#   #/ # # /  #  ", "W": "#   #/#   #/#   #/# # #/# # #/## ##/#   #",
    "Y": "#   #/#   #/ # # /  #  /  #  /  #  /  #  ",
    "a": " ### /    #/ ####/#   #/ ####", "b": "#    /#    /#### /#   #/#   #/#   #/#### ",
    "c": " ####/#    /#    /#    / ####", "d": "    #/    #/ ####/#   #/#   #/#   #/ ####",
    "e": " ### /#   #/#####/#    / ####", "f": "  ##/ #  /####/ #  / #  / #  / #  ",
    "g": " ####/#   #/ ####/    #/ ### ", "h": "#    /#    /#### /#   #/#   #/#   #/#   #",
    "i": " # /   /## / # / # / # /###", "ı": "## / # / # / # /###",
    "j": "  #/   / ##/  #/  #/# #/ # ", "k": "#   /#   /#  #/# # /##  /# # /#  #",
    "l": "## / # / # / # / # / # /###", "m": "## ##/# # #/# # #/#   #/#   #",
    "n": "#### /#   #/#   #/#   #/#   #", "o": " ### /#   #/#   #/#   #/ ### ",
    "p": "#### /#   #/#### /#    /#    ", "r": "# ##/##  /#   /#   /#   ",
    "s": " ####/#    / ### /    #/#### ", "t": " #  / #  /### / #  / #  / # #/  # ",
    "u": "#   #/#   #/#   #/#   #/ ####", "v": "#   #/#   #/#   #/ # # /  #  ",
    "w": "#   #/#   #/# # #/# # #/ # # ", "y": "#   #/#   #/ ####/    #/#### ",
    "z": "#####/   # /  #  / #   /#####",
    "đ": "  ###/    #/ ####/#   #/#   #/#   #/ ####", "ł": "## / # / ##/## / # / # /###",
    "ơ": "     #/ ### #/#   # /#   # /#   # / ###  ", "ư": "     #/#   ##/#   # /#   # /#   # / #### ",
    "Α": "=A", "Ε": "=E", "α": " ## #/#  # /#  # /#  # / ## #", "γ": "#   #/#   #/ # # /  #  /  #  ",
    "ε": " ####/#    / ### /#    / ####", "η": "#### /#   #/#   #/#   #/    #",
    "ι": "#  /#  /#  /#  / ##", "κ": "#  # /# #  /##   /# #  /#  # ", "ν": "#   #/#   #/#   #/ # # /  #  ",
    "ο": "=o", "π": "#####/ # # / # # / # # / #  #", "ρ": " ### /#   #/#   #/#### /#    ",
    "σ": " ####/#  # /#   #/#   #/ ### ",
    "В": "#### /#   #/#   #/#### /#   #/#   #/#### ", "П": "#####/#   #/#   #/#   #/#   #/#   #/#   #",
    "а": "=a", "г": "####/#   /#   /#   /#   ", "е": "=e", "з": "#### /    #/ ### /    #/#### ",
    "и": "#   #/#  ##/# # #/##  #/#   #", "к": "#  #/# # /##  /# # /#  #", "л": "  ###/ #  #/ #  #/ #  #/#   #",
    "м": "#   #/## ##/# # #/#   #/#   #", "н": "#   #/#   #/#####/#   #/#   #", "п": "#####/#   #/#   #/#   #/#   #",
    "р": "=p", "с": "=c", "т": "#####/  #  /  #  /  #  /  #  ", "у": "=y", "ч": "#   #/#   #/ ####/    #/    #",
    "ы": "#    #/#    #/###  #/#  # #/###  #", "ь": "#   /#   /### /#  #/### ", "ю": "#  ## /# #  #/###  #/# #  #/#  ## ",
}
# Above: the last row is one free row over the letter. Below: from the line on.
ABOVE = {"\u0301": "   # /  #  ", "\u0308": " # # ", "\u030a": "  #  / # # /  #  ", "\u0302": "  #  / # # ",
         "\u0306": "#   #/ ### ", "\u0309": " ##  /   # /  #  ", "\u0300": " #   /  #  "}
BELOW = {"\u0323": "     /  #  ", "\u0327": "  #  / ##  ", "\u0326": "     /  #  / #   ", "\u0328": "   # /   ##"}
SPACE = 4


def rows(s):
    return s.split("/")


def letter(ch):
    """-> {(x, y)}, width; y = 0 is the top of a capital, 6 stands on the line."""
    base, marks = ch, ""
    if ch not in LETTERS:
        d = unicodedata.normalize("NFD", ch)
        base, marks = d[0], d[1:]
        # The horn is part of the letter.
        for m, horned in (("\u031b", {"o": "ơ", "u": "ư"}),):
            if m in marks:
                base, marks = horned[base], marks.replace(m, "")
    if base == "i" and any(m in ABOVE for m in marks):
        base = "ı"
    pic = LETTERS[base]
    pic = rows(LETTERS[pic[1]] if pic[0] == "=" else pic)
    w = max(map(len, pic))
    dots = {(x, 7 - len(pic) + y) for y, r in enumerate(pic) for x, c in enumerate(r) if c == "#"}
    # Marks sit over the letter without its horn.
    body = 5 if base in "ơư" else w
    top = min(y for x, y in dots if x < 5)
    for m in marks:
        p = rows(ABOVE.get(m) or BELOW[m])
        y0 = top - 1 - len(p) if m in ABOVE else 7
        off = (body - 5) // 2
        new = {(x + off, y0 + y) for y, r in enumerate(p) for x, c in enumerate(r) if c == "#"}
        dots |= new
        if m in ABOVE:
            top = y0
    return dots, w


def word(text):
    whole = drawn()
    if text in whole:
        return whole[text]
    dots, x = set(), 0
    for ch in text:
        if ch == " ":
            x += SPACE - 1
            continue
        d, w = letter(ch)
        dots |= {(x + a, y) for a, y in d}
        x += w + 1
    return dots


def drawn():
    """words.txt: "= WORD [rows above the capital's top]" and its rows after "|"."""
    out, cur, up, y = {}, None, 0, 0
    for l in (HERE / "words.txt").read_text(encoding="utf-8").splitlines():
        if l.startswith("= "):
            cur, _, n = l[2:].partition(" @")
            up, y = int(n or 0), 0
            out[cur] = set()
        elif l.startswith("|"):
            out[cur] |= {(x, y - up) for x, c in enumerate(l[1:]) if c == "#"}
            y += 1
    return out


def words():
    """text -> languages"""
    out = {}
    for f in sorted(LANGS.glob("*.lang")):
        d = dict(l.split("=", 1) for l in f.read_text(encoding="utf-8").splitlines() if "=" in l)
        for k in KEYS:
            out.setdefault(d.get(k) or "", []).append(f.stem)
    if "" in out:
        sys.exit(f"no word for {out['']}")
    return out


def grid(dots):
    x0, x1 = min(x for x, _ in dots), max(x for x, _ in dots)
    y0, y1 = min(y for _, y in dots), max(y for _, y in dots)
    return y0, ["".join("#" if (x, y) in dots else " " for x in range(x0, x1 + 1)) for y in range(y0, y1 + 1)]


def table():
    out = ["// Made by tools/splash-check/words.py, not by hand. Chinese, Japanese and Korean:\n"
           "// Fusion Pixel 12px, SIL Open Font License 1.1.\n"
           "/// The word, its first row (0 = the top of a capital), its columns, its rows:\n"
           "/// bit 0 = the first column.\n"
           "pub const WORDS: &[(&str, i64, i64, &[u128])] = &[\n"]
    for t in sorted(words()):
        y0, g = grid(word(t))
        if len(g[0]) > 128:
            sys.exit(f"{t}: {len(g[0])} columns, 128 at most")
        bits = ", ".join(hex(sum(1 << x for x, c in enumerate(r) if c == "#")) for r in g)
        out.append(f'    ("{t}", {y0}, {len(g[0])}, &[{bits}]),\n')
    return "".join(out) + "];\n"


if __name__ == "__main__":
    arg = sys.argv[1] if len(sys.argv) > 1 else ""
    if arg == "--show":
        for t, langs in words().items():
            if len(sys.argv) < 3 or sys.argv[2] in langs:
                print(t, langs, *grid(word(t))[1], sep="\n")
    elif arg == "--check":
        try:
            t = table()
        except KeyError as e:
            sys.exit(f"no dots for {e}: add it to LETTERS or words.txt")
        old = [str(o) for o in OUT if not o.exists() or o.read_text(encoding="utf-8") != t]
        if old:
            sys.exit(f"old, run tools/splash-check/words.py: {old}")
    else:
        for o in OUT:
            o.write_text(table(), encoding="utf-8")
