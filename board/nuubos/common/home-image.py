#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""nuubUI compressed (nuubui-home.erofs), and which parts of the program its
start reads (nuubui-home.hot: "offset length file" lines, asked for ahead by
nuubos-first in that order).

home-image.py MKFS_EROFS TARGET_DIR ORDER_LD

EROFS and not squashfs: mounted without a loop device, which serves one
request at a time, and unpacked by all the cores as the blocks arrive.

Beside the program what it reads before its first line, for the start at
boot (nuubos-first): its libraries (lib/, the C library too: less than half of
its 1.6 MB to read this way) and fontconfig's settings in one file. One read in a row
instead of some forty files looked up one after the other.

The functions of the first picture are the first in the file (order.ld,
tools/fntrace); the pointer tables (.data.rel.ro) and what follows are read
whole by the loader. The rest is read when it is needed.
"""
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile

BLOCK = 1 << 16
# 9: 13 s on the PC, 13.6 MB; 19 takes minutes for a few percent.
LEVEL = "9"
# Of the constants the start reads both ends (tools/fntrace/pages.py); between
# them are 3.7 MB of tables for breaking lines in Chinese, Japanese, Thai...
RODATA_FIRST, RODATA_LAST = 528 << 10, 440 << 10


# Found by its full path, and nothing in the others since glibc 2.34.
SHARED = re.compile(r"ld-linux|libpthread|libdl|librt")


def pack(mkfs, folder, image):
    if os.path.exists(image):
        os.remove(image)
    subprocess.run([mkfs, "-zzstd,level=" + LEVEL, "-C%d" % BLOCK, "-T0", "--all-root", "--workers=4", image, folder],
                   check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def sections(elf):
    """name -> (offset, size) of a little endian ELF file, 64 or 32 bit."""
    wide = elf[4] == 2
    shoff = struct.unpack_from("<Q", elf, 40)[0] if wide else struct.unpack_from("<I", elf, 32)[0]
    size, count, names = struct.unpack_from("<HHH", elf, 58 if wide else 46)
    heads = [struct.unpack_from("<IIQQQQ" if wide else "<IIIIII", elf, shoff + i * size) for i in range(count)]
    base = heads[names][4]
    return {elf[base + h[0]:elf.index(b"\0", base + h[0])].decode(): (h[4], h[5]) for h in heads}


def needed(elf):
    """The libraries an ELF file asks for."""
    at = sections(elf)
    if ".dynamic" not in at:
        return []
    names, (start, size) = at[".dynstr"][0], at[".dynamic"]
    tag, step = ("<QQ", 16) if elf[4] == 2 else ("<II", 8)
    tags = [struct.unpack_from(tag, elf, start + i) for i in range(0, size, step)]
    return [elf[names + v:elf.index(b"\0", names + v)].decode() for t, v in tags if t == 1]


def libraries(target, elf):
    """name -> file of all the libraries of elf, theirs too."""
    found, todo = {}, needed(elf)
    while todo:
        name = todo.pop()
        if name in found or SHARED.match(name):
            continue
        path = next(p for p in (os.path.join(target, d, name) for d in ("usr/lib", "lib")) if os.path.exists(p))
        found[name] = path
        with open(path, "rb") as f:
            todo += needed(f.read())
    return found


def font_settings(etc_fonts):
    """fonts.conf with the files it includes in their place."""
    def body(path):
        with open(path, encoding="utf-8") as f:
            text = re.sub(r"<!--.*?-->", "", f.read(), flags=re.S)
        text = re.search(r"<fontconfig>(.*)</fontconfig>", text, re.S).group(1)
        text = re.sub(r"<description[^>]*>.*?</description>", "", text, flags=re.S)
        return re.sub(r"\n\s*", "\n", text)

    folder = os.path.join(etc_fonts, "conf.d")
    parts = "".join(body(os.path.join(folder, f)) for f in sorted(os.listdir(folder))
                    if f[0].isdigit() and f.endswith(".conf"))
    main_file, count = re.subn(r"<include[^>]*>conf\.d</include>", lambda _: parts, body(os.path.join(etc_fonts, "fonts.conf")))
    if count != 1:
        sys.exit("home-image: fonts.conf includes no conf.d")
    return ('<?xml version="1.0"?>\n<!DOCTYPE fontconfig SYSTEM "urn:fontconfig:fonts.dtd">\n'
            "<fontconfig>" + main_file + "</fontconfig>\n")


def main():
    mkfs, target, order = sys.argv[1:]
    image, hot = (target + "/usr/lib/nuubos/nuubui-home." + e for e in ("erofs", "hot"))
    with open(target + "/usr/bin/nuubui-home", "rb") as f:
        elf = f.read()
    with tempfile.TemporaryDirectory() as d:
        folder = d + "/image"
        os.makedirs(folder + "/lib")
        shutil.copy(target + "/usr/bin/nuubui-home", folder)
        for name, path in libraries(target, elf).items():
            shutil.copy(path, folder + "/lib/" + name)
        with open(folder + "/fonts.conf", "w", encoding="utf-8") as f:
            f.write(font_settings(target + "/etc/fonts"))
        pack(mkfs, folder, image)
        write_hot(elf, order, hot, folder)


def write_hot(elf, order, hot, folder):
    with open(order) as f:
        kb = re.search(r"functions, (\d+) KB", f.readline())
    at = sections(elf)
    # Functions are aligned: a little more than their sizes together.
    first = at[".text"][0] + int(kb.group(1)) * 1024 * 104 // 100 if kb else len(elf)
    table, size = at[".rodata"]
    parts = blocks([(0, first), (table, table + RODATA_FIRST), (table + size - RODATA_LAST, table + size),
                    (at[".data.rel.ro"][0], len(elf))], len(elf))
    # First what the kernel and the loader read before anything runs: the
    # program's first block and its pointer tables, the libraries.
    lines = [(a, b - a, "nuubui-home") for a, b in [(0, BLOCK)] + parts[-1:] + parts[:-1]]
    lines[2:2] = [(0, os.path.getsize(folder + "/fonts.conf"), "fonts.conf")]
    lines[2:2] = library_blocks(os.path.join(os.path.dirname(order), "libraries.hot"), folder)
    with open(hot, "w") as f:
        f.writelines("%d %d %s\n" % line for line in lines)


def library_blocks(listed, folder):
    """The parts of the libraries the start reads; one not in the list whole."""
    with open(listed) as f:
        blocks = {w[0]: w[1:] for w in (line.split() for line in f) if w and w[0] != "#"}
    out = []
    for name in sorted(os.listdir(folder + "/lib")):
        size = os.path.getsize(folder + "/lib/" + name)
        for part in blocks.get(name, ["0-%d" % (size // BLOCK)]):
            a, b = (int(x) * BLOCK for x in part.split("-"))
            if a < size:
                out.append((a, min(size, b + BLOCK) - a, "lib/" + name))
    return out


def blocks(parts, end):
    """The parts in whole blocks, those that touch as one."""
    found = []
    for a, b in parts:
        a, b = a // BLOCK * BLOCK, min(end, (b + BLOCK - 1) // BLOCK * BLOCK)
        if found and a <= found[-1][1]:
            found[-1] = (found[-1][0], max(b, found[-1][1]))
        else:
            found.append((a, b))
    return found


main()
