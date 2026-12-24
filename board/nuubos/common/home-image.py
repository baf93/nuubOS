#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""nuubUI compressed (nuubui-home.sqfs), and which bytes of that file its start
reads (nuubui-home.hot: "offset length" lines, read ahead by nuubos-first).

home-image.py MKSQUASHFS TARGET_DIR ORDER_LD

In front of the program what it reads before its first line, for the start at
boot (nuubos-first): its libraries (lib/, all but the C library, which the
whole system uses) and fontconfig's settings in one file. One read in a row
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
SUPERBLOCK = 96


# With the whole system: ld.so, and what the C library brings.
SHARED = re.compile(r"ld-linux|libc\.so|libpthread|libdl|librt")


def pack(mksquashfs, folder, image):
    """The files of lib/ first, then the settings, then the program."""
    files = sorted(os.path.relpath(os.path.join(d, f), folder) for d, _, fs in os.walk(folder) for f in fs)
    first = [f for f in files if f != "nuubui-home"]
    order = folder + ".sort"
    with open(order, "w") as f:
        f.writelines("%s %d\n" % (name, 1000 - i) for i, name in enumerate(first))
    subprocess.run([mksquashfs, folder, image, "-noappend", "-no-fragments", "-sort", order, "-quiet", "-no-progress", "-all-root",
                    "-b", str(BLOCK), "-comp", "zstd", "-Xcompression-level", "19"],
                   check=True, stdout=subprocess.DEVNULL)


def packed_size(mksquashfs, folder, data):
    """Bytes the blocks of folder take in an image, of its program only data:
    they come first, in order."""
    with tempfile.TemporaryDirectory() as d:
        shutil.copytree(folder, d + "/r")
        with open(d + "/r/nuubui-home", "wb") as f:
            f.write(data)
        pack(mksquashfs, d + "/r", d + "/i")
        with open(d + "/i", "rb") as f:
            inode_table = struct.unpack_from("<Q", f.read(SUPERBLOCK), 64)[0]
        return inode_table - SUPERBLOCK


def sections(elf):
    """name -> (offset, size) of a 64 bit little endian ELF file."""
    shoff = struct.unpack_from("<Q", elf, 40)[0]
    size, count, names = struct.unpack_from("<HHH", elf, 58)
    heads = [struct.unpack_from("<IIQQQQ", elf, shoff + i * size) for i in range(count)]
    base = heads[names][4]
    return {elf[base + h[0]:elf.index(b"\0", base + h[0])].decode(): (h[4], h[5]) for h in heads}


def needed(elf):
    """The libraries an ELF file asks for."""
    at = sections(elf)
    if ".dynamic" not in at:
        return []
    names, (start, size) = at[".dynstr"][0], at[".dynamic"]
    tags = [struct.unpack_from("<QQ", elf, start + i) for i in range(0, size, 16)]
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
    mksquashfs, target, order = sys.argv[1:]
    image, hot = (target + "/usr/lib/nuubos/nuubui-home." + e for e in ("sqfs", "hot"))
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
        pack(mksquashfs, folder, image)
        write_hot(mksquashfs, folder, elf, order, image, hot)


def write_hot(mksquashfs, folder, elf, order, image, hot):
    with open(order) as f:
        kb = re.search(r"functions, (\d+) KB", f.readline())
    at = sections(elf)
    # Functions are aligned: a little more than their sizes together.
    first = at[".text"][0] + int(kb.group(1)) * 1024 * 104 // 100 if kb else len(elf)
    first = min(len(elf), (first + BLOCK - 1) // BLOCK * BLOCK)
    last = at[".data.rel.ro"][0] // BLOCK * BLOCK
    end = os.path.getsize(image)
    lines = [(0, SUPERBLOCK + packed_size(mksquashfs, folder, elf[:first]))]
    if last > first:
        # The image's own tables and the loader's part first: nothing runs before.
        tail = SUPERBLOCK + packed_size(mksquashfs, folder, elf[:last])
        lines.insert(0, (tail, end - tail))
    with open(hot, "w") as f:
        f.writelines("%d %d\n" % line for line in lines)


main()
