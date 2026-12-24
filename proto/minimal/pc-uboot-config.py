#!/usr/bin/env python3
"""Does U-Boot's Kconfig take a fragment? On a copy of the built source: nothing is compiled.

  pc-uboot-config.py COPY_OF_UBOOT_SOURCE CROSS_COMPILE FRAGMENT
"""
import re, subprocess, sys
src, cross, fragment = sys.argv[1:4]
base = open(src + '/.config.base').read()

def config(extra):
    open(src + '/.config', 'w').write(base + extra)
    r = subprocess.run(['make', '-C', src, 'CROSS_COMPILE=' + cross, 'olddefconfig'], capture_output=True, text=True)
    if r.returncode: sys.exit(r.stdout[-1500:] + r.stderr[-1500:])
    return dict(re.findall(r'^(CONFIG_\w+)=(.*)$', open(src + '/.config').read(), re.M))

text = open(fragment).read()
old, new = config(''), config(text)
asked = dict(re.findall(r'^(CONFIG_\w+)=(.*)$', text, re.M)) | {k: None for k in re.findall(r'^# (CONFIG_\w+) is not set', text, re.M)}
lost = [k for k, v in asked.items() if new.get(k) != v]
print('not taken:', ' '.join(lost) or 'none')
print('options =y:', sum(v == 'y' for v in old.values()), '->', sum(v == 'y' for v in new.values()))
print('SPL changed:', ' '.join(k for k in sorted(old.keys() | new.keys()) if 'SPL' in k and old.get(k) != new.get(k)) or 'no')
print('gone, not asked for:', ' '.join(sorted(k for k in old.keys() - new.keys() if k not in asked)))
print('new or changed:', ' '.join(f'{k}={v}' for k, v in sorted(new.items()) if old.get(k) != v))
sys.exit(bool(lost))
