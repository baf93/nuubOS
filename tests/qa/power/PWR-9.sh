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
import ctypes, os, sys
libc = ctypes.CDLL(None)
libc.mmap.restype = ctypes.c_void_p
libc.mmap.argtypes = [ctypes.c_void_p, ctypes.c_size_t] + [ctypes.c_int] * 3 + [ctypes.c_long]
fd = os.open('/dev/mem', os.O_RDWR | os.O_SYNC)
h = libc.mmap(None, 0x10000, 3, 1, fd, 0x6000000)
p = libc.mmap(None, 0x1000, 3, 1, fd, 0x6010000)
b = lambda o: ctypes.c_uint8.from_address(h + o)
rext = ctypes.c_uint32.from_address(p + 4)
if 'spoil' in sys.argv:
    b(0x1ff).value = 3
    b(0x3006).value = 0xff
    rext.value = 0xffff0000
print('mute=%x plug=%x/%x phy=%04x' % (b(0x1ff).value, b(0x184).value & 1, b(0x3006).value & 2, rext.value >> 16))
P
good='mute=0 plug=0/0 phy=80c0'
was="$(remote 'python3 /tmp/qa-hdmi.py')"
check "the HDMI controller is set up ($was)" test "$was" = "$good" || qa_done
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
check "one display is on" test "$(remote 'cat /sys/class/drm/card*-*/enabled | grep -cx enabled')" = 1
qa_done
