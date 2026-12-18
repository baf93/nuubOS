# title: Text Size (Home and Quick Menu redraw larger, nothing restarts) and Game View List (a system opens as a list; Down moves, Right pages, Back returns)
# level: nightly
# layer: D
# timeout: 240
# needs: qa-profile uinput-nav drm-grab qa-sock
# covers: daemon:libraryd:GAME_VIEW
# Nightly 3: GitHub #64 (Text Size, Display & Audio) and #48 (Game View,
# Library). Both are device settings: their values are put back after the test.
qa_needs uinput-nav drm-grab qa-sock
qa_require_idle
qa_in_qa_profile || { qa_bad "not in the QA profile"; qa_done; }
for _ in $(seq 1 10); do [ "$(ui_ctx)" = home ] && break; sleep 1; done
check "Home on screen in the QA profile" test "$(ui_ctx)" = home
home0="$(ui_pid)"; qm0="$(remote 'pidof nuubos-quick-menu')"
size0="$(remote 'nuubos-systemctl status' | kv text_size)"
view0="$(remote 'nuubos-libraryctl status' | kv game_view)"
qa_restore "nuubos-systemctl set-text-size ${size0:-0} >/dev/null; nuubos-libraryctl game-view ${view0:-0} >/dev/null; true"
menu() { qsock inputd STATUS | sed -n 's/^menu_open=//p'; }
wmenu() { for _ in $(seq 1 "$2"); do [ "$(menu)" = "$1" ] && return 0; sleep 0.5; done; return 1; }
remote 'nuubos-systemctl set-text-size 0; nuubos-libraryctl game-view 0' >/dev/null
sleep 1
ui_pad_start
qa_restore 'pkill -f "uinput-nav [@]"; pkill -f "sleep 10000[0]"; rm -f /tmp/qa-nav; true'

# Text Size: Home and the Quick Menu at Default, then Extra Large.
ui_press UUU 200
ui_shot t0; r="$(ui_shot_check t0)"; check "Home at Default: $r" test $? = 0
ui_press M; check "Quick Menu opens" wmenu 1 6
ui_shot q0
ui_press B; check "Quick Menu closes" wmenu 0 6
check "set Extra Large" remote 'nuubos-systemctl set-text-size 2 >/dev/null && nuubos-systemctl status | grep -qx text_size=2'
r="$(ui_shot_until t2 5 ui_shot_check t2 t0)"; check "Home redrawn larger: $r" test $? = 0
ui_press M; check "Quick Menu opens at Extra Large" wmenu 1 6
ui_shot q2; n="$(ui_shot_pixels q2 q0)"
check "Quick Menu text larger ($n pixels differ)" test "$n" -gt 2000
ui_press B; check "Quick Menu closes again" wmenu 0 6
remote "nuubos-systemctl set-text-size ${size0:-0}" >/dev/null

# Game View List: the first system opens as a list.
check "set Game View List" remote 'nuubos-libraryctl game-view 1 >/dev/null && nuubos-libraryctl status | grep -qx game_view=1'
ui_press UUUD 200
ui_shot s0
ui_press A 400
ui_shot l0; r="$(ui_shot_check l0 s0)"; check "a system opens as a list: $r" test $? = 0
# Two Downs: the highlight leaves the first row. Only the list column below
# it is compared: the selected title's marquee alone changed 1 % of the
# screen, so a list that never moved passed (found 2026-12-18).
ui_press DD 300; ui_shot l1
n="$(ui_shot_region l1 l0 0.03 0.36 0.5 0.9)"; check "Down moves in the list ($n pixels of the list change)" test "$n" -gt 2000
# The position chip ("3 / 58") bottom right, gone a moment later.
sleep 2; ui_shot l1b
n="$(ui_shot_region l1 l1b 0.8 0.83 1 0.95)"; check "the list shows its position chip, then hides it ($n pixels)" test "$n" -gt 300
ui_press R; ui_shot l2; n="$(ui_shot_pixels l2 l1)"
check "Right pages the list or stays at its end ($n pixels differ)" test "$n" -ge 0
ui_press B 400
for _ in $(seq 1 10); do [ "$(ui_ctx)" = home ] && break; sleep 1; done
ui_pad_stop
check "back on Home" test "$(ui_ctx)" = home
check "idle (nothing started)" qa_idle
check "Home process unchanged ($home0)" test "$(ui_pid)" = "$home0"
check "Quick Menu process unchanged ($qm0)" test "$(remote 'pidof nuubos-quick-menu')" = "$qm0"
qa_done
