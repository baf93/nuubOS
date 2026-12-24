#!/usr/bin/env python3
"""pc-prof.py PROF PROGRAM START_HEX [ROWS] [UNDER]: share of the samples per
function, by itself and with what it calls. UNDER: only samples inside a
function of that name."""
import collections, re, subprocess, sys
base = int(sys.argv[3], 16); rows = int(sys.argv[4]) if len(sys.argv) > 4 else 20; under = sys.argv[5] if len(sys.argv) > 5 else ''
S = [[int(a, 16) - base - (i > 0) for i, a in enumerate(l.split())] for l in open(sys.argv[1]) if l.strip()]
ours = sorted({a for s in S for a in s if 0 <= a < 1 << 28})
out = subprocess.run(['addr2line', '-afCie', sys.argv[2]], input='\n'.join('%x' % a for a in ours), capture_output=True, text=True).stdout
def short(x):
    x = re.sub(r'::h[0-9a-f]{16}$', '', x)
    while re.search(r'<[^<>]*>', x): x = re.sub(r'<[^<>]*>', lambda m: '' if len(m[0]) > 60 or not m[0].startswith('<') else '{' + m[0][1:-1].split('::')[-1] + '}', x)
    return x[:110]
name = {}
for part in re.split(r'^0x', out, flags=re.M)[1:]:
    l = part.splitlines(); name[int(l[0], 16)] = [short(x) for x in l[1::2]]
self_, all_ = collections.Counter(), collections.Counter(); n = 0
for s in S:
    f = [y for a in s for y in name.get(a, ['(library)'])]
    if under and not any(under in y for y in f): continue
    n += 1; self_[name.get(s[0], ['(library)'])[-1]] += 1
    for y in set(f): all_[y] += 1
print(n, 'samples')
for t in self_, all_:
    for k, v in t.most_common(rows if t is self_ else rows * 4): print('%5.1f%%  %s' % (v * 100 / n, k))
    print()
