#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""nuubUI compressed (nuubui-home.sqfs), and which bytes of that file its start
reads (nuubui-home.hot: "offset length" lines, read ahead by nuubos-first).

home-image.py MKSQUASHFS PROGRAM ORDER_LD IMAGE HOT

The functions of the first picture are the first in the file (order.ld,
tools/fntrace); the pointer tables (.data.rel.ro) and what follows are read
whole by the loader. The rest is read when it is needed.
"""
import os
import re
import struct
import subprocess
import sys
import tempfile

BLOCK = 1 << 16
SUPERBLOCK = 96


def pack(mksquashfs, program, image):
    subprocess.run([mksquashfs, program, image, "-noappend", "-quiet", "-no-progress", "-all-root",
                    "-b", str(BLOCK), "-comp", "zstd", "-Xcompression-level", "19"],
                   check=True, stdout=subprocess.DEVNULL)


def packed_size(mksquashfs, data):
    """Bytes the blocks of data take in an image: they come first, in order."""
    with tempfile.TemporaryDirectory() as d:
        with open(d + "/nuubui-home", "wb") as f:
            f.write(data)
        pack(mksquashfs, d + "/nuubui-home", d + "/i")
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


def main():
    mksquashfs, program, order, image, hot = sys.argv[1:]
    pack(mksquashfs, program, image)
    with open(program, "rb") as f:
        elf = f.read()
    with open(order) as f:
        kb = re.search(r"functions, (\d+) KB", f.readline())
    at = sections(elf)
    # Functions are aligned: a little more than their sizes together.
    first = at[".text"][0] + int(kb.group(1)) * 1024 * 104 // 100 if kb else len(elf)
    first = min(len(elf), (first + BLOCK - 1) // BLOCK * BLOCK)
    last = at[".data.rel.ro"][0] // BLOCK * BLOCK
    end = os.path.getsize(image)
    lines = [(0, SUPERBLOCK + packed_size(mksquashfs, elf[:first]))]
    if last > first:
        # The loader's part first: nothing runs before it.
        tail = SUPERBLOCK + packed_size(mksquashfs, elf[:last])
        lines.insert(0, (tail, end - tail))
    with open(hot, "w") as f:
        f.writelines("%d %d\n" % line for line in lines)


main()
