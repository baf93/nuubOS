# title: A USB keyboard and mouse plugged in while a program is open: what is typed, the pointer, click and wheel arrive; nothing stays pressed after unplugging
# level: nightly
# layer: D
# timeout: 60
# The Terminal is the witness: a script typed into it writes down the mouse
# reports it gets (xterm modes 1003, 1006).
qa_require_idle
w() { for _ in $(seq 1 "$3"); do [ "$(remote 'nuubos-termctl status' | kv "$1")" = "$2" ] && return 0; sleep 1; done; return 1; }
qa_restore 'nuubos-termctl quit >/dev/null 2>&1; rm -f /tmp/qa-kbm.py /tmp/qa-kbm-see.py /tmp/qa-kbm.out /tmp/qk'
remote 'rm -f /tmp/qa-kbm.out /tmp/qk; cat > /tmp/qa-kbm-see.py' <<'P'
import os, re, select, sys, termios, time, tty
old = termios.tcgetattr(0); tty.setraw(0)
os.write(1, b'\033[?1003h\033[?1006h'); open('/tmp/qk', 'w').write('ready')
got = b''; end = time.time() + 12
while time.time() < end:
    if select.select([0], [], [], 0.2)[0]: got += os.read(0, 4096)
    if b'q' in got: break
os.write(1, b'\033[?1003l\033[?1006l'); termios.tcsetattr(0, termios.TCSANOW, old)
ev = re.findall(rb'\033\[<(\d+);(\d+);(\d+)([Mm])', got)
b = [(int(x[0]), x[3]) for x in ev]; at = {(x[1], x[2]) for x in ev}
keys = re.sub(rb'\033\[<[\d;]+[Mm]', b'', got)
open('/tmp/qa-kbm.out', 'w').write('moves=%d\nleft=%d\nright=%d\nwheel_up=%d\nwheel_down=%d\nkeys=%s\n' % (
    len(at), ((0, b'M') in b) and ((0, b'm') in b), ((2, b'M') in b) and ((2, b'm') in b), (64, b'M') in b, (65, b'M') in b, keys.decode()))
P
remote 'cat > /tmp/qa-kbm.py' <<'P'
import fcntl, os, struct, time
KEYS = {c: k for row, first in (('qwertyuiop', 16), ('asdfghjkl', 30), ('zxcvbnm', 44), ('1234567890', 2)) for k, c in enumerate(row, first)}
KEYS.update({' ': 57, '\n': 28, '-': 12, '/': 53, '.': 52})
def dev(name, keys, rel):
    f = os.open('/dev/uinput', os.O_WRONLY)
    fcntl.ioctl(f, 0x40045564, 1)
    for k in keys: fcntl.ioctl(f, 0x40045565, k)
    if rel:
        fcntl.ioctl(f, 0x40045564, 2)
        for r in rel: fcntl.ioctl(f, 0x40045566, r)
    fcntl.ioctl(f, 0x405c5503, struct.pack('HHHH80sI', 3, 0x1209, 0x7171, 1, name, 0)); fcntl.ioctl(f, 0x5501)
    return f
def ev(f, *e):
    for t, c, v in e + ((0, 0, 0),): os.write(f, struct.pack('qqHHi', 0, 0, t, c, v))
    time.sleep(0.02)
def tap(f, k): ev(f, (1, k, 1)); ev(f, (1, k, 0))
def typed(s):
    for c in s:
        if c == '_': continue
        tap(kb, KEYS[c])
kb = dev(b'QA keyboard', range(1, 112), None); ms = dev(b'QA mouse', (272, 273, 274), (0, 1, 8)); time.sleep(1)
typed('python3 /tmp/qa-kbm-see.py\n')
for _ in range(50):
    if os.path.exists('/tmp/qk'): break
    time.sleep(0.1)
for _ in range(12): ev(ms, (2, 0, 9), (2, 1, 6))
tap(ms, 272); tap(ms, 273); ev(ms, (2, 8, 1)); time.sleep(.1); ev(ms, (2, 8, -1)); time.sleep(.1)
typed('abc')
# Unplugged with a key down: it must be let go, or it repeats for ever.
ev(kb, (1, KEYS['x'], 1)); os.close(kb); time.sleep(1.5)
kb = dev(b'QA keyboard', range(1, 112), None); time.sleep(0.8); typed('q'); time.sleep(0.5)
P
remote 'nuubos-termctl open' >/dev/null
check "Terminal open" w state running 10
sleep 1.5
remote 'python3 /tmp/qa-kbm.py'
out="$(remote 'cat /tmp/qa-kbm.out 2>/dev/null')"; qa_log "$(tr '\n' ' ' <<<"$out")"
check "typed: the command ran" test -n "$out"
check "the pointer moves" test "$(kv moves <<<"$out")" -ge 4
for k in left right wheel_up wheel_down; do check "$k" test "$(kv $k <<<"$out")" = 1; done
keys="$(kv keys <<<"$out")"
check "keys: abc, x once, q after plugging in again ($keys)" test "$keys" = abcxq
remote 'nuubos-termctl quit' >/dev/null; check "closed, back to idle" w state idle 10
qa_done
