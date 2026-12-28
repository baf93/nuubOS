# title: Settings with the buttons: Syncthing off and on again without the guide, the Beacon game opens, plays and closes
# level: nightly
# layer: D
# needs: qa-profile uinput-nav
# timeout: 120
# Discord, 2026-12-28 (TraceFractal): turning Syncthing on again opened the setup guide.
qa_needs uinput-nav
qa_require_idle
qa_in_qa_profile || { qa_bad "not in the QA profile"; qa_done; }
pid="$(ui_pid)"
sync_is() { local i; for i in $(seq 1 30); do [ "$(remote 'nuubos-syncctl status' </dev/null | kv enabled)" = "$1" ] && return 0; sleep 0.5; done; return 1; }
diff_pct() { python3 - "$QA_RUN/shots/$1.ppm" "$QA_RUN/shots/$2.ppm" <<'PY'
import sys
a, b = (open(p, 'rb').read().split(b'\n', 3)[3] for p in sys.argv[1:3])
n = range(0, min(len(a), len(b)), 33)
print(100 * sum(a[i:i+3] != b[i:i+3] for i in n) // len(n))
PY
}
[ "$(ui_ctx)" = home ] || qa_skip "Home is not on screen (context $(ui_ctx))"
was="$(remote 'nuubos-syncctl status' | kv enabled)"
qa_restore "[ '$was' = 1 ] && nuubos-syncctl enable || nuubos-syncctl disable; pkill -f 'uinput-nav [@]'; pkill -f 'sleep 10000[0]'; rm -f /tmp/qa-nav; true"
# Set up once (it has its key), then off.
remote 'nuubos-syncctl enable' >/dev/null; sync_is 1
for _ in $(seq 1 40); do [ "$(remote 'nuubos-syncctl status' </dev/null | kv ready)" = 1 ] && break; sleep 0.5; done
check "set up once: the profile has its key" test "$(remote 'nuubos-syncctl status' | kv setup)" = 1
remote 'nuubos-syncctl disable' >/dev/null; sync_is 0
ui_pad_start
# Settings > Gaming > Syncthing (the row after System Settings, RetroAchievements, four of PICTURE, four of SAVES).
ui_press S 300; sleep 1; ui_press UUUUUUUUDDDA 150; ui_press DDDDDDDDDDA 200; sleep 1
ui_shot sync-off
ui_press A 300
check "A turns it on" sync_is 1
sleep 2; ui_shot sync-on
n="$(diff_pct sync-off sync-on)"
qa_log "$n % of the screen differs"
ui_press A 300   # in the guide it would choose a kind of device instead
check "still on the switch, not in the guide: A turns it off" sync_is 0
ui_press BBB 400
for _ in $(seq 1 10); do [ "$(ui_ctx)" = home ] && break; sleep 0.5; done
check "back on Home" test "$(ui_ctx)" = home
# Settings > System > System Information: five times A on the nuubOS row.
ui_press S 300; sleep 1; ui_press UUUUUUUUDDDDDDDA 150; ui_press DDDA 250; sleep 1; ui_shot info
ui_press AAAAA 250; sleep 4; ui_shot beacon-1
n="$(diff_pct info beacon-1)"
check "five times A opens Beacon ($n % of the screen differs)" test "$n" -gt 20
ui_press A 300; ui_press LLRRL 200; sleep 2; ui_shot beacon-2
n="$(ui_shot_pixels beacon-1 beacon-2)"
check "the game moves ($n pixels)" test "${n:-0}" -gt 500
ui_press B 400; sleep 1; ui_shot info-2
n="$(diff_pct info info-2)"
check "Back closes it, on System Information ($n % differs)" test "$n" -lt 3
ui_press BBB 400
for _ in $(seq 1 10); do [ "$(ui_ctx)" = home ] && break; sleep 0.5; done
check "back on Home" test "$(ui_ctx)" = home
ui_pad_stop
check "Home never restarted" test "$(ui_pid)" = "$pid"
qa_done
