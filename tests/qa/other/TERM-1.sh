# title: Terminal app: opens, on-screen keyboard shows, takes the same buttons as Home's (X, Y) and hides, closes
# level: rc
# layer: D
# timeout: 90
# needs: qa-profile uinput-nav drm-grab
# covers: daemon:termd:KEYBOARD
# On the minimal stack foot ended at once, "OK" all the same: no clipboard
# (2026-12-26). So it must be drawn, and still there a moment later.
qa_require_idle
# The pad first: it sets the theme, which colours the keyboard.
ui_pad_start
sleep 2.5
ui_shot term-home
w() { for _ in $(seq 1 "$3"); do [ "$(remote 'nuubos-termctl status' | kv "$1")" = "$2" ] && return 0; sleep 1; done; return 1; }
remote 'nuubos-termctl open' >/dev/null
check "session running" w state running 10
remote 'nuubos-termctl keyboard 1' >/dev/null; check "keyboard shown" w keyboard 1 5
r="$(ui_shot_until term-kb 6 ui_shot_check term-kb term-home)"; check "terminal and keyboard drawn: $r" test $? = 0
check "still running" w state running 1
qa_restore 'pkill -f "uinput-nav [@]"; pkill -f "sleep 10000[0]"; rm -f /tmp/qa-nav; nuubos-termctl status | grep -q "^state=running" && nuubos-termctl quit; true'
sleep 0.5
remote 'nuubos-termctl status' | grep -q '^keyboard=1' || remote 'nuubos-termctl keyboard 1' >/dev/null
# The keyboard's half of the screen: the prompt above has a cursor.
kpx() { ui_shot "$1"; ui_shot_region "$1" "$2" 0 0.55 1 1; }
ui_shot tk0
ui_press N; n="$(kpx tk1 tk0)"; check "X gives capitals ($n pixels change)" test "$n" -gt 300
ui_press NN; n="$(kpx tk3 tk0)"; check "X twice more: small letters again ($n pixels differ)" test "$n" -lt 20
ui_press A; n="$(kpx tka tk0)"; check "A types the letter ($n pixels change)" test "$n" -gt 5
ui_press W; n="$(kpx tky tk0)"; check "Y deletes it ($n pixels differ)" test "$n" -lt 20
ui_pad_stop
remote 'nuubos-termctl keyboard toggle' >/dev/null; check "keyboard toggled off" w keyboard 0 5
remote 'nuubos-termctl quit' >/dev/null; check "closed, back to idle" w state idle 10
qa_done
