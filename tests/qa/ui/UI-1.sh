# title: UI on the console: Settings opens with Start, every category opens and draws, back to Home; the UI never restarts
# level: nightly
# layer: D
# timeout: 240
# needs: qa-profile uinput-nav drm-grab
qa_needs uinput-nav drm-grab
qa_require_idle
# QA profile only: in a profile with the swapped layout A/B change meaning.
qa_in_qa_profile || { qa_bad "not in the QA profile"; qa_done; }
for _ in $(seq 1 10); do [ "$(ui_ctx)" = home ] && break; sleep 1; done
[ "$(ui_ctx)" = home ] || qa_skip "Home is not on screen (context $(ui_ctx)): not touching the UI"
pid0="$(ui_pid)"
ui_pad_start
qa_restore 'pkill -f "uinput-nav [@]"; pkill -f "sleep 10000[0]"; rm -f /tmp/qa-nav; true'
check "Home capture" bash -c "ui_shot home && ui_shot_check home"
ui_press S
check "Start opens Settings (ui-context settings)" ui_wait_ctx settings 5
ui_shot settings_0; r="$(ui_shot_check settings_0 home)"; check "Settings drawn: $r" test $? = 0
prev=settings_0
for i in 1 2 3 4 5 6 7; do
    ui_press D
    ui_shot "rail_$i"
    r="$(ui_shot_check "rail_$i" "$prev")"; check "category $i selected: $r" test $? = 0
    prev="rail_$i"
done
# Back to the first category, open each page with A and come back with B.
ui_press UUUUUUU 150
for i in 0 1 2 3 4 5 6 7; do
    [ "$i" -gt 0 ] && ui_press D
    ui_press A
    ui_shot "page_$i"
    r="$(ui_shot_check "page_$i")"; check "page $i opens and draws: $r" test $? = 0
    ui_press B
done
ui_press B
ui_press B
check "back to Home (ui-context home)" ui_wait_ctx home 5
ui_pad_stop
check "the UI never restarted (nuubui-home pid $pid0)" test "$(ui_pid)" = "$pid0"
qa_log "captures: $QA_RUN/shots/"
qa_done
