# title: Minimal stack at Home: one process on the display, no labwc or Mesa, memory budget, quiet at rest, the menu's plane never goes off (no flash)
# level: nightly
# layer: D
# needs: qa-profile uinput-nav qa-sock
# timeout: 120
# docs/dev/minimal-stack.md. Skipped on labwc.
ui_direct || qa_skip "the UI runs on labwc (nuubos-ui-direct on, then restart)"
qa_needs uinput-nav qa-sock
qa_require_idle
qa_in_qa_profile || { qa_bad "not in the QA profile"; qa_done; }
ui_wait_ctx home 10 || qa_skip "Home is not on screen (context $(ui_ctx))"
pid="$(ui_pid)"
check "one nuubUI ($pid)" test "$(wc -w <<<"$pid")" = 1
check "no labwc, no Quick Menu process" bash -c "! remote 'pidof labwc nuubos-quick-menu'"
check "the game's Wayland socket is there" remote '[ -S /run/nuubos/wayland-runtime/wayland-0 ]'
# Home starts before the GPU's driver: games must be told of the GPU all the same (version 4 names it; with 3 OpenGL fails).
offer="$(remote 'python3 -' <<'PY'
import socket, struct
s = socket.socket(socket.AF_UNIX); s.settimeout(5); s.connect('/run/nuubos/wayland-runtime/wayland-0')
s.sendall(struct.pack('<IHHI', 1, 1, 12, 2) + struct.pack('<IHHI', 1, 0, 12, 3))
b, done = b'', False
while not done:
    b += s.recv(4096)
    while len(b) >= 8:
        o, op, n = struct.unpack('<IHH', b[:8])
        if len(b) < n: break
        m, b = b[8:n], b[n:]
        if o == 2 and op == 0 and b'zwp_linux_dmabuf_v1' in m: print(struct.unpack('<I', m[-4:])[0])
        if o == 3: done = True
PY
)"
gpu="$(remote '[ -e /dev/dri/renderD128 ] && echo 4 || echo 3')"
check "games are offered the GPU: linux-dmabuf $offer (expected $gpu)" test "$offer" = "$gpu"
check "emud is told not to delay frames itself" remote '[ -e /run/nuubos/wayland-runtime/late-frames ]'
check "no 3D driver loaded" bash -c "! remote 'grep -qE \"libgallium|libEGL|libvulkan\" /proc/$pid/maps'"
# A start counts as good after a while (nuubos-ui-direct STEADY).
tries=1; for _ in $(seq 1 20); do tries="$(remote 'nuubos-ui-direct status' | kv tries)"; [ "$tries" = 0 ] && break; sleep 3; done
check "no failed start counted" test "$tries" = 0
own="$(remote "awk '/^(Anonymous|Swap):/{s+=\$2} END{print int(s/1024)}' /proc/$pid/smaps_rollup")"
# A TV: covers 1.8 times the panel's pixels and more of them on screen (42 MB, 2026-12-27).
most=33; [ "$(remote 'cat /sys/class/drm/card0-HDMI-A-1/status')" = connected ] && most=44
check "own memory at Home: $own MB (at most ${QA_DIRECT_HOME_MB:-$most})" test "$own" -le "${QA_DIRECT_HOME_MB:-$most}"
switches() { remote "cat /proc/$pid/task/*/status 2>/dev/null | awk '/ctxt_switches/{s+=\$2} END{print s}'"; }
a="$(switches)"; sleep 10; b="$(switches)"; rest=$(( (b - a) / 10 ))
check "at rest: $rest wakeups a second (at most ${QA_DIRECT_WAKES:-15})" test "$rest" -le "${QA_DIRECT_WAKES:-15}"
remote 'grep -q debugfs /proc/mounts || mount -t debugfs none /sys/kernel/debug'
planes() { remote "grep -c '^.fb=[1-9]' /sys/kernel/debug/dri/0/state"; }
wplanes() { for _ in $(seq 1 "$2"); do [ "$(planes)" = "$1" ] && return 0; sleep 1; done; return 1; }
check "Home and the empty menu's plane, always on (off and on again it flashes)" wplanes 2 8
ui_pad_start
qa_restore 'pkill -f "uinput-nav [@]"; pkill -f "sleep 10000[0]"; rm -f /tmp/qa-nav; true'
ui_shot min_home; ui_press M
check "the menu open: the same two planes" wplanes 2 4
ui_shot min_menu; r="$(ui_shot_check min_menu min_home)"; check "Home and menu together in a screenshot: $r" test $? = 0
ui_press M
sleep 5
check "the menu closed for a while: its plane is still on" wplanes 2 1
ui_pad_stop
check "same process at the end" test "$(ui_pid)" = "$pid"
qa_done
