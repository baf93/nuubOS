# title: The console sleeps by itself after the set time, also with a stick whose resting value flickers
# level: nightly
# layer: D
# needs: sleep-ok
# timeout: 170
# GitHub #73: every line of the raw input stream started the idle time over, a
# noisy stick or a pad with a little drift kept the console awake for ever.
qa_needs sleep-ok
qa_require_idle
st="$(remote 'nuubos-systemctl status')"
min="$(kv sleep_after_min <<<"$st")"; hs="$(kv hypersleep <<<"$st")"
qa_restore 'kill $(cat /tmp/qa-noisy.pid); rm -f /tmp/qa-noisy.py /tmp/qa-noisy.pid'
qa_restore "nuubos-systemctl set-sleep $min; nuubos-systemctl set-hypersleep $hs; echo 0 > /sys/class/rtc/rtc1/wakealarm"
remote 'cat > /tmp/qa-noisy.py' <<'P'
import fcntl, os, struct, time
f = os.open('/dev/uinput', os.O_WRONLY)
for req, vals in ((0x40045564, (1, 3)), (0x40045565, (0x130, 0x131, 0x133, 0x134, 0x13b)), (0x40045567, (0, 1))):
    for v in vals:
        fcntl.ioctl(f, req, v)
for axis in (0, 1):
    fcntl.ioctl(f, 0x401c5504, struct.pack('<HHiiiiii', axis, 0, 0, -1000, 1000, 0, 0, 0))
fcntl.ioctl(f, 0x405c5503, struct.pack('<HHHH80sI', 6, 0x6e75, 0x73, 1, b'nuubOS noisy pad', 0))
fcntl.ioctl(f, 0x5501)
v = 20
while True:
    v = -v
    os.write(f, struct.pack('<qqHHi', 0, 0, 3, 0, 60 + v) + struct.pack('<qqHHi', 0, 0, 0, 0, 0))
    time.sleep(0.2)
P
remote 'nohup python3 /tmp/qa-noisy.py >/dev/null 2>&1 & echo $! > /tmp/qa-noisy.pid' </dev/null
sleep 2
n="$(remote 'python3 -c "
import socket
s = socket.socket(socket.AF_UNIX); s.connect(\"/run/nuubos/inputd.sock\"); s.sendall(b\"SUBSCRIBE CONTROLLERS\n\"); s.settimeout(2); n = 0
try:
    while n < 5: n += s.recv(4096).count(b\"RAW \")
except OSError: pass
print(n)"')"
check "the noisy stick reaches the input service ($n events)" test "${n:-0}" -ge 5
ok="$(remote 'cat /sys/power/suspend_stats/success')"
remote "nuubos-systemctl set-hypersleep 0; nuubos-systemctl set-sleep 1; echo 0 > /sys/class/rtc/rtc1/wakealarm; echo +85 > /sys/class/rtc/rtc1/wakealarm" >/dev/null
sleep 50
check "awake before the time is over" test "$(remote 'cat /sys/power/suspend_stats/success')" = "$ok"
sleep 38
now=""
for _ in $(seq 1 25); do now="$(remote 'cat /sys/power/suspend_stats/success' 2>/dev/null)"; [ -n "$now" ] && break; sleep 1; done
check "it slept by itself after one minute" test -n "$now" -a "$now" != "$ok"
qa_done
