# title: Home in the QA profile: rows and cards move, a system opens its grid, a game opens its start sheet or starts; back to Home; nothing restarts
# level: nightly
# layer: D
# timeout: 240
# needs: qa-profile uinput-nav drm-grab
qa_needs uinput-nav drm-grab
qa_require_idle
qa_in_qa_profile || { qa_bad "not in the QA profile"; qa_done; }
for _ in $(seq 1 10); do [ "$(ui_ctx)" = home ] && break; sleep 1; done
check "Home on screen in the QA profile" test "$(ui_ctx)" = home
home0="$(ui_pid)"
ui_pad_start
qa_restore 'pkill -f "uinput-nav [@]"; pkill -f "sleep 10000[0]"; rm -f /tmp/qa-nav; true'
qa_restore 'nuubos-emuctl status | grep -q "^state=running" && nuubos-emuctl quit; true'
# Home keeps its row: left on the last one by a test before, Down had nowhere
# to go and looked lost (2026-12-30). From the top, once the pad's toast is gone.
ui_press UUUUUUUU 200; sleep 3
ui_shot h0; r="$(ui_shot_check h0)"; check "Home drawn: $r" test $? = 0
prev=h0
for i in 1 2 3; do ui_press D; ui_shot "h_row_$i"; r="$(ui_shot_check "h_row_$i" "$prev")"; check "row $i: $r" test $? = 0; prev="h_row_$i"; done
ui_press UUU 200; ui_press D
for i in 1 2; do ui_press R; ui_shot "h_card_$i"; r="$(ui_shot_check "h_card_$i" "$prev")"; check "card $i: $r" test $? = 0; prev="h_card_$i"; done
ui_press L
ui_press A
ui_shot h_open; r="$(ui_shot_check h_open "$prev")"; check "A opens what is focused: $r" test $? = 0
ui_press A 400
sleep 2
st="$(remote 'nuubos-emuctl status' | kv state)"
ui_shot h_game; r="$(ui_shot_check h_game h_open)"; check "A on a game: start sheet or the game ($st): $r" test $? = 0
if [ "$st" = running ]; then
    remote 'nuubos-emuctl quit' >/dev/null
    for _ in $(seq 1 20); do qa_idle && break; sleep 1; done
fi
ui_press BBB 400
for _ in $(seq 1 10); do [ "$(ui_ctx)" = home ] && break; sleep 1; done
ui_pad_stop
check "back on Home" test "$(ui_ctx)" = home
check "idle (no game left running)" qa_idle
check "Home process unchanged ($home0)" test "$(ui_pid)" = "$home0"
qa_done
