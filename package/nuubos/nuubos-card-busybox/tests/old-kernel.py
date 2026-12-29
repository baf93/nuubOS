#!/usr/bin/env python3
# The card's busybox runs on the stock system's kernel 4.9: no system call newer than that may be left
# without a way back (old-kernel.c). Reads the built program; needs a build of platform ssd202d.
# Run: python3 package/nuubos/nuubos-card-busybox/tests/old-kernel.py
import glob, os, re, subprocess, sys
top = os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../../..')
out = os.path.join(top, 'output/ssd202d')
exe = glob.glob(out + '/build/nuubos-card-busybox-*/busybox_unstripped')
if not exe:
    print('[SKIP] no build of the card busybox'); sys.exit(0)
dump = subprocess.run([out + '/host/bin/arm-buildroot-linux-gnueabihf-objdump', '-d', exe[0]], capture_output=True, text=True, check=True).stdout
# In the program but not on the way of the commands start.sh uses, or glibc goes on without them.
known = {'__tls_init_tp', '__clock_settime', '__clock_settime64', '__clock_nanosleep_time64', '__utimensat', '__utimensat64',
         '__utimensat64_helper', '__futex_abstimed_wait64', '__futex_abstimed_wait_cancelable64', '__futex_lock_pi64',
         '__clone3', '__spawni_child', '__faccessat'}
name, new, ours = '', set(), set()
for line in dump.splitlines():
    m = re.match(r'[0-9a-f]+ <(.*)>:', line)
    if m:
        name = m[1]
    m = re.search(r'\tmov[ws.]*\t(?:ip|r7), #(\d+)', line)
    if m and 397 <= int(m[1]) <= 480:
        new.add((name, int(m[1])))
bad = [n for n in new if n[0] not in known]
for want in ('__clock_gettime64', '__fstatat64_time64'):
    if want in {n for n, _ in new} or '<%s>:' % want not in dump:
        bad.append((want, 'not ours'))
if bad:
    print('[FAIL] calls the 4.9 kernel does not have:', sorted(map(str, bad))); sys.exit(1)
print('[PASS] card busybox on the stock kernel')
