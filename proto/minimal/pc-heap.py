#!/usr/bin/env python3
"""Readable form of pc-heap.c's file: pc-heap.py HEAP PROGRAM [START_HEX] [ROWS]: the biggest places, by our nearest function."""
import collections, re, subprocess, sys
rows = [l.split() for l in open(sys.argv[1])]; exe = sys.argv[2]; base = int(sys.argv[3], 16) if len(sys.argv) > 3 else 0
size = int(subprocess.run(['stat', '-Lc', '%s', exe], capture_output=True, text=True).stdout)
adr = sorted({int(a, 16) - base for r in rows for a in r[2:] if 0 <= int(a, 16) - base < size * 2})
out = subprocess.run(['addr2line', '-fCe', exe], input='\n'.join('%x' % (a - 1) for a in adr), capture_output=True, text=True).stdout.splitlines()
name = {a: re.sub(r'::h[0-9a-f]{16}$', '', re.sub(r'<.*?>', '', out[i * 2])) + ' ' + '/'.join(out[i * 2 + 1].split('/')[-3:]) for i, a in enumerate(adr)}
skip = re.compile(r'^(alloc|core|std|<?alloc::|hashbrown|__rust|malloc|memmap|_?_?rg_|\?\?)|/(alloc|core|std)/src|library/')
tot = collections.Counter(); num = collections.Counter(); total = 0
for r in rows:
    fr = [name.get(int(a, 16) - base, '(lib)') for a in r[2:]]
    own = [f for f in fr if not skip.search(f)] or fr
    k = '\n        '.join(own[:int(sys.argv[5]) if len(sys.argv) > 5 else 4]); tot[k] += int(r[0]); num[k] += int(r[1]); total += int(r[0])
print('total %.1f MB in %d blocks' % (total / 1048576, sum(num.values())))
for k, v in tot.most_common(int(sys.argv[4]) if len(sys.argv) > 4 else 25): print('%7.0f KB %6d  %s' % (v / 1024, num[k], k))
