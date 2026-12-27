# title: The HDMI output works after a sleep: its controller is set up again, a moved cable is seen
# level: nightly
# layer: D
# needs: sleep-ok
# timeout: 120
# HyperSleep takes the power of the HDMI controller and its PHY. They came back
# with reset values: every interrupt muted (TV unplugged with a game open: black
# panel) and the PHY without its reference setting (red picture; user,
# 2026-12-26). An RTC wake may keep them, so the test puts the reset values
# there before the sleep. No TV needed. Kernel patch 0129.
# The display engine's scalers: those in use must have their coefficients, each
# one read a value of the driver's lan2 table (menu red on a TV, all random; user,
# 2026-12-27; kernel patch 0132). Only a HyperSleep ended with the power key broke
# it by itself, so the test puts random values there too, and takes the power's
# place for the sound (the AHUB's reset; a sound plays over the sleep, only with
# a TV). A dark TV called on by the software fails too (picture=). After a HyperSleep by hand run the test again: its first check is that one.
qa_needs sleep-ok
qa_require_idle
hs="$(remote 'nuubos-systemctl status' | kv hypersleep)"
if [ "$hs" = 1 ]; then
    remote 'nuubos-systemctl set-hypersleep 0' >/dev/null
    qa_restore 'nuubos-systemctl set-hypersleep 1'
fi
qa_restore 'rm -f /tmp/qa-hdmi.py'
# hdmi [spoil]: top-level mute, mute and mask of the plug interrupts, the PHY's
# resistor setting. Healthy: 0 c2 d (or fd with the receiver sense off) 80c0.
remote 'cat > /tmp/qa-hdmi.py' <<'P'
import ctypes, os, sys, time
libc = ctypes.CDLL(None)
libc.mmap.restype = ctypes.c_void_p
libc.mmap.argtypes = [ctypes.c_void_p, ctypes.c_size_t] + [ctypes.c_int] * 3 + [ctypes.c_long]
tv = open('/sys/class/drm/card0-HDMI-A-1/enabled').read().strip() == 'enabled'
fd = os.open('/dev/mem', os.O_RDWR | os.O_SYNC)
h = libc.mmap(None, 0x10000, 3, 1, fd, 0x6000000)
p = libc.mmap(None, 0x1000, 3, 1, fd, 0x6010000)
b = lambda o: ctypes.c_uint8.from_address(h + o)
rext = ctypes.c_uint32.from_address(p + 4)
if 'spoil' in sys.argv:
    b(0x1ff).value = 3
    b(0x3006).value = 0xff
    rext.value = 0xffff0000
    if tv:
        # The mixer's memory takes a write once it has ended its frame.
        rt = ctypes.c_uint32.from_address(libc.mmap(None, 0x1000, 3, 1, fd, 0x1008000) + 0x140)
        rt.value = 0
        time.sleep(.06)
        for vsu in (0x1144000, 0x1204000):
            v = libc.mmap(None, 0x1000, 3, 1, fd, vsu)
            for bank in (0x200, 0x400, 0x600):
                for i in range(32): ctypes.c_uint32.from_address(v + bank + i * 4).value = 0x12345678 + i
            ctypes.c_uint32.from_address(v).value |= 0x10
        rt.value = 1
        time.sleep(.06)
        ahub = ctypes.c_uint32.from_address(libc.mmap(None, 0x1000, 3, 1, fd, 0x3001000) + 0xa6c)
        was = ahub.value
        ahub.value = was & ~0x10000
        time.sleep(.001)
        ahub.value = was
lan2 = {int(x, 16) for x in '4000 140ff 33ffe 43ffd 63efc ff083dfc a3bfb ff0d39fb ff0f37fb ff1136fa fe1433fb fe1631fb fd192ffb fd1c2cfb fd1f29fb fc2127fc fc2424fc fc2721fc fb291ffd fb2c1cfd fb2f19fd fb3116fe fb3314fe fa3611ff fb370fff fb390dff fb3b0a00 fc3d08ff fc3e0600 fd3f0400 fe3f0300 ff400100'.split()}
wrong = []
for ch, attr in (2, 0x1141000), (8, 0x1201000):
    a = libc.mmap(None, 0x1000, 1, 1, fd, attr)
    v = libc.mmap(None, 0x1000, 1, 1, fd, attr + 0x3000)
    w = lambda o: ctypes.c_uint32.from_address(v + o).value
    if ctypes.c_uint32.from_address(a).value & w(0) & 1:
        bad = sum(w(b + i * 4) not in lan2 for b in (0x200, 0x400, 0x600) for i in range(32))
        if bad: wrong.append('ch%d:%d/96' % (ch, bad))
print('scalers=%s' % (','.join(wrong) or 'ok'), end=' ')
# With a TV: its mixer runs and the PHY has its lock, so a picture goes out.
rt = ctypes.c_uint32.from_address(libc.mmap(None, 0x1000, 1, 1, fd, 0x1008000) + 0x140).value & 1
print('picture=%s' % ('ok' if not tv or rt and b(0x3004).value & 1 else 'none'), end=' ')
# The codec's Line Out: both switches on, volume 31 (0xa5c, next to the AHUB's
# 0xa6c, is its reset: the console's own speaker went silent, 2026-12-27).
codec = ctypes.c_uint32.from_address(libc.mmap(None, 0x1000, 1, 1, fd, 0x5096000) + 0x310).value
print('speaker=%s' % ('ok' if codec & 0x281f == 0x281f else '%x' % codec), end=' ')
print('mute=%x plug=%x/%x phy=%04x' % (b(0x1ff).value, b(0x184).value & 1, b(0x3006).value & 2, rext.value >> 16))
P
good='scalers=ok picture=ok speaker=ok mute=0 plug=0/0 phy=80c0'
was="$(remote 'python3 /tmp/qa-hdmi.py')"
check "the HDMI controller is set up ($was)" test "$was" = "$good" || qa_done
tv="$(remote 'cat /sys/class/drm/card0-HDMI-A-1/enabled')"
if [ "$tv" = enabled ]; then
    qa_restore 'pkill -f "[a]play.*qa-pwr9"'
    remote 'ln -sf /dev/zero /tmp/qa-pwr9; (aplay -q -D default -t raw -f S16_LE -r 48000 -c 2 /tmp/qa-pwr9 >/dev/null 2>&1 &)' </dev/null
    sleep 2
fi
# Three seconds running: a sink stuck after the sleep starts again and again.
plays() { remote 'f=/proc/asound/HDMI/pcm0p/sub0/status; n=0; for i in 1 2 3 4 5 6 7 8; do a=$(grep hw_ptr $f); sleep 1; b=$(grep hw_ptr $f); if [ -n "$b" ] && [ "$a" != "$b" ]; then n=$((n + 1)); else n=0; fi; [ $n = 3 ] && exit 0; done; exit 1'; }
[ "$tv" = enabled ] && check "a sound plays on the TV" plays
spoilt="$(remote 'python3 /tmp/qa-hdmi.py spoil')"
check "its registers can be spoilt ($spoilt)" test "$spoilt" != "$good"
ok="$(remote 'cat /sys/power/suspend_stats/success')"
remote 'echo 0 > /sys/class/rtc/rtc1/wakealarm; echo +12 > /sys/class/rtc/rtc1/wakealarm; (sleep 1; nuubos-systemctl sleep) >/dev/null 2>&1 &' </dev/null
sleep 12
for _ in $(seq 1 30); do now="$(remote 'cat /sys/power/suspend_stats/success' 2>/dev/null)"; [ -n "$now" ] && [ "$now" != "$ok" ] && break; sleep 1; done
check "slept and woke" test -n "$now" -a "$now" != "$ok" || qa_done
sleep 3
is="$(remote 'python3 /tmp/qa-hdmi.py')"
check "the HDMI controller is set up again ($is)" test "$is" = "$good"
[ "$tv" = enabled ] && check "the sound goes on" plays
check "one display is on" test "$(remote 'cat /sys/class/drm/card*-*/enabled | grep -cx enabled')" = 1
qa_done
