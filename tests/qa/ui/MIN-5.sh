# title: Minimal stack: a game that crashes gives Home back, the profile picker, videos of every kind move and the menu opens over them
# level: nightly
# layer: D
# needs: qa-profile uinput-nav qa-sock
# changes: qa-profile
# timeout: 300
ui_direct || qa_skip "the UI runs on labwc (nuubos-ui-direct on, then restart)"
qa_needs uinput-nav qa-sock
qa_require_idle
qa_in_qa_profile || { qa_bad "not in the QA profile"; qa_done; }
pid="$(ui_pid)"; qa="$(qa_profile_id)"
qa_restore 'pkill -f "uinput-nav [@]"; pkill -f "sleep 10000[0]"; rm -f /tmp/qa-nav; nuubos-usersctl cancel-switch >/dev/null; true'
ui_pad_start

# The game ends by itself: the screen goes back to Home, drawn whole.
for sys in gba snes nes gb; do
    id="$(remote "nuubos-libraryctl games system:$sys" | sed -n 's/^game=//p' | head -n1 | cut -f1)"; [ -n "$id" ] && break
done
if [ -n "$id" ]; then
    ui_shot m5home
    check "$sys: launched" test "$(remote "nuubos-emuctl launch $id new")" = OK
    for _ in $(seq 1 30); do [ "$(remote 'nuubos-emuctl status' | kv state)" = running ] && break; sleep 1; done
    sleep 3
    remote 'kill -SEGV $(pidof retroarch)'
    t0="$(date +%s%N)"; for _ in $(seq 1 60); do qa_idle && [ "$(ui_ctx)" = home ] && break; sleep 0.25; done
    check "the game crashed: idle, Home is back ($(( ($(date +%s%N) - t0) / 1000000 )) ms)" qa_idle
    sleep 3; ui_shot m5after; r="$(ui_shot_check m5after)"; check "Home is drawn: $r" test $? = 0
    check "nuubUI is the same process" test "$(ui_pid)" = "$pid"
fi

# The profile picker over Home, Back closes it, the profile stays.
remote 'nuubos-usersctl request-switch' >/dev/null
check "the profile picker is open" ui_wait_ctx user-picker 5
sleep 1; ui_shot m5pick; r="$(ui_shot_check m5pick m5after)"; check "and drawn: $r" test $? = 0
ui_press B
check "Back closes it" ui_wait_ctx home 5
check "still the QA profile" qa_in_qa_profile

# Videos: H.264 in hardware, a width Panfrost cannot import (GitHub #2/#35:
# blue), HEVC, and one that only the CPU decodes.
state() { qsock mediad STATUS | kv state; }
video() {  # video NAME FFMPEG-ARGS...
    local n="$1"; shift
    [ -s "$QA_RUN/$n" ] || ffmpeg -v error -f lavfi -i "$1" -f lavfi -i "sine=440:r=48000" -t 14 "${@:2}" -c:a aac -b:a 64k -y "$QA_RUN/$n" </dev/null || { qa_log "$n: ffmpeg here cannot make it"; return; }
    remote "cat > /tmp/$n" < "$QA_RUN/$n"
    qa_restore "rm -f /tmp/$n"
    check "$n: accepted" test "$(qsock mediad "PLAY\\t/tmp/$n\\t0" | head -n1)" = OK
    for _ in $(seq 1 20); do [ "$(state)" = playing ] && break; sleep 0.5; done
    sleep 5; ui_shot "m5$n-a"; sleep 0.7; ui_shot "m5$n-b"
    r="$(ui_shot_check "m5$n-a" m5home)"; check "$n: on the screen ($(qsock mediad STATUS | kv codec)): $r" test $? = 0
    check "$n: its own colours, not one ($(ui_colours "m5$n-a"))" test "$(ui_colours "m5$n-a")" -ge 4
    # A picture read while the next one was drawn into it had black bands (2026-12-26).
    check "$n: the picture is whole ($(ui_black "m5$n-a") % black in the middle of its half)" test "$(ui_black "m5$n-a")" -lt 3
    r="$(ui_shot_pixels "m5$n-b" "m5$n-a")"; check "$n: it moves ($r pixels)" test "$r" -gt 500
}
# Of red, green, blue, yellow, cyan, magenta: how many cover some of the screen.
ui_colours() {
    python3 - "$QA_RUN/shots/$1.ppm" <<'P'
import sys, collections
a = open(sys.argv[1], 'rb').read().split(b'\n', 3)[3]
c = collections.Counter(tuple(v > 127 for v in a[i:i + 3]) for i in range(0, len(a) - 2, 3 * 31))
n = sum(c.values()); print(sum(v > n * 0.005 for k, v in c.items() if any(k) and not all(k)))
P
}
# Black, % of the band from 12 to 45 % of the height (a square panel has the
# video at the top, a wide one all over).
ui_black() {
    python3 - "$QA_RUN/shots/$1.ppm" <<'P'
import sys
m, size, _, a = open(sys.argv[1], 'rb').read().split(b'\n', 3)
w, h = map(int, size.split()); px = [a[(y * w + x) * 3:][:3] for y in range(h * 12 // 100, h * 45 // 100, 4) for x in range(w // 5, w * 4 // 5, 7)]
print(sum(max(p) < 40 for p in px) * 100 // len(px))
P
}
if command -v ffmpeg >/dev/null; then
    ui_shot m5home
    t0="$(remote 'cut -d. -f1 /proc/uptime')"
    video h264.mp4 'testsrc2=s=1280x720:r=30' -c:v libx264 -preset veryfast -pix_fmt yuv420p
    ui_press M; ui_shot m5over; r="$(ui_shot_pixels m5over m5h264.mp4-b)"; check "the menu over the video ($r pixels)" test "$r" -gt 20000; ui_press M
    video wide.mp4 'testsrc2=s=1480x1080:r=24' -c:v libx264 -preset veryfast -pix_fmt yuv420p
    video hevc.mp4 'testsrc2=s=1920x1080:r=24' -c:v libx265 -preset ultrafast -x265-params log-level=error -pix_fmt yuv420p
    video cpu.mkv 'testsrc2=s=640x480:r=25' -c:v libx264 -preset veryfast -pix_fmt yuv444p
    # HEVC stood still for 2-4 s at its start, the decoder reading memory
    # given back (kernel 0127, 2026-12-26): nearly every second start.
    for _ in 1 2 3 4; do for n in wide.mp4 hevc.mp4; do qsock mediad "PLAY\\t/tmp/$n\\t0" >/dev/null; sleep 1.5; done; done
    bad="$(remote dmesg | sed 's/^\[ *//; s/\]//' | awk -v t="$t0" '$1 > t' | grep -E 'cedrus.*(timed out|error)|iommu.*fault' | head -n3)"
    check "no fault of the video decoder${bad:+: $bad}" test -z "$bad"
    qsock mediad STOP >/dev/null
    for _ in $(seq 1 20); do [ "$(state)" = idle ] && break; sleep 0.5; done
    check "stopped, Home again" ui_wait_ctx home 5
fi
ui_pad_stop
check "nuubUI never restarted" test "$(ui_pid)" = "$pid"
qa_done
