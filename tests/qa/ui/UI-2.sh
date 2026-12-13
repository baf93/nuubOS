# title: Quick Menu on Home: opens with the Menu key (inputd menu_open), rows move and draw (Down/Up only), closes; nothing restarts
# level: nightly
# layer: D
# timeout: 180
# needs: qa-profile uinput-nav drm-grab qa-sock
qa_needs uinput-nav drm-grab qa-sock
qa_require_idle
# QA profile only (2026-12-13: in a profile with the swapped layout B is
# confirm, and B on Home started a game).
qa_in_qa_profile || { qa_bad "not in the QA profile"; qa_done; }
for _ in $(seq 1 10); do [ "$(ui_ctx)" = home ] && break; sleep 1; done
[ "$(ui_ctx)" = home ] || qa_skip "Home is not on screen (context $(ui_ctx))"
menu() { qsock inputd STATUS | sed -n 's/^menu_open=//p'; }
wmenu() { for _ in $(seq 1 "$2"); do [ "$(menu)" = "$1" ] && return 0; sleep 0.5; done; return 1; }
qm0="$(remote 'pidof nuubos-quick-menu')"; home0="$(ui_pid)"
check "Quick Menu closed at the start" test "$(menu)" = 0
ui_pad_start
qa_restore 'pkill -f "uinput-nav [@]"; pkill -f "sleep 10000[0]"; rm -f /tmp/qa-nav; true'
ui_shot qm_before
ui_press M
check "Menu key opens the Quick Menu (inputd menu_open=1)" wmenu 1 6
ui_shot qm_open; r="$(ui_shot_check qm_open qm_before)"; check "Quick Menu drawn: $r" test $? = 0
prev=qm_open
for i in 1 2 3 4; do
    ui_press D; ui_shot "qm_row_$i"; r="$(ui_shot_check "qm_row_$i" "$prev")"; check "row $i: $r" test $? = 0; prev="qm_row_$i"
done
# A vertical panel: only Down/Up here. Never A, Left or Right: they act on the
# focused row (volume and brightness sliders, Sleep, Power Off).
for i in 1 2 3; do
    ui_press U; ui_shot "qm_up_$i"; r="$(ui_shot_check "qm_up_$i" "$prev")"; check "back up $i: $r" test $? = 0; prev="qm_up_$i"
done
ui_press B
check "B closes the Quick Menu (menu_open=0)" wmenu 0 6
ui_press M; check "opens again" wmenu 1 6
ui_press M; check "Menu key closes it" wmenu 0 6
ui_pad_stop
check "back on Home" test "$(ui_ctx)" = home
check "Quick Menu process unchanged ($qm0)" test "$(remote 'pidof nuubos-quick-menu')" = "$qm0"
check "Home process unchanged ($home0)" test "$(ui_pid)" = "$home0"
qa_done
