#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""nuubUI's link order from a trace of its first calls (fntrace.c).

order.py addresses NM PROGRAM > functions.txt     what fntrace takes
order.py order NM PROGRAM TRACE... > order.ld     the linker's order
order.py pages NM PROGRAM PAGES > order.ld        the same from pages.py: what is
                                                  in the pages the start touched
order.py libraries NM PROGRAM PAGES > libraries.hot   the 64 KB blocks it touched

PROGRAM is the one with symbols, in the package's build directory; the
traced one must be the same build. Functions that are in no trace stay
where the linker puts them; names of a later build that no longer exist
are ignored, so an old order costs a little speed and nothing else.
docs/dev/minimal-stack.md "The link order".
"""
import subprocess
import sys


def functions(nm, program):
    """address -> names, functions with a size only."""
    out = subprocess.run([nm, "-S", "--defined-only", program], check=True, capture_output=True, text=True).stdout
    found = {}
    for line in out.splitlines():
        f = line.split()
        if len(f) == 4 and f[2] in "tTwW" and int(f[1], 16) >= 4:
            found.setdefault(int(f[0], 16), []).append((f[3], int(f[1], 16)))
    return found


def libraries(pages):
    print("# Written by tools/fntrace/order.py libraries: which 64 KB blocks of its libraries nuubUI's\n"
          "# start reads. An old list costs a little speed and nothing else.")
    with open(pages) as f:
        for path, *touched in (line.split() for line in f):
            name = path.rsplit("/", 1)[1]
            if ".so" not in name or name.startswith("ld-"):
                continue
            runs = []
            for b in sorted({int(p) // 16 for p in touched}):
                if runs and b == runs[-1][1] + 1:
                    runs[-1][1] = b
                else:
                    runs.append([b, b])
            print(name, " ".join("%d-%d" % tuple(r) for r in runs))


def main():
    if len(sys.argv) < 4 or sys.argv[1] not in ("addresses", "order", "pages", "libraries"):
        sys.exit(__doc__)
    if sys.argv[1] == "libraries":
        return libraries(sys.argv[4])
    found = functions(sys.argv[2], sys.argv[3])
    if sys.argv[1] == "pages":
        with open(sys.argv[4]) as f:
            pages = {int(p) for line in f if line.split()[0].endswith("/nuubui-home") for p in line.split()[1:]}
        write({a: True for a in sorted(found)
               if any(p in pages for p in range(a // 4096, (a + found[a][0][1] - 1) // 4096 + 1))}, found)
        return
    if sys.argv[1] == "addresses":
        for a in sorted(found):
            print("%x" % a)
        return
    seen = {}
    for trace in sys.argv[4:]:
        with open(trace) as f:
            for line in f:
                a = int(line.split()[1], 16)
                if a in found and a not in seen:
                    seen[a] = True
    write(seen, found)


def write(seen, found):
    size = sum(found[a][0][1] for a in seen)
    print("/* Written by tools/fntrace/order.py: %d functions, %d KB. */" % (len(seen), size // 1024))
    print(".text : {")
    for a in seen:
        for name, _ in found[a]:
            print(" *(.text.%s .text.unlikely.%s)" % (name, name))
    print("}")


main()
