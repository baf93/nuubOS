# title: Theme gallery: opened from Settings with the buttons, a colour of the theme chosen with Down and worn with A, then back
# level: nightly
# layer: D
# needs: qa-profile uinput-nav
# timeout: 90
qa_needs uinput-nav
qa_require_idle
qa_in_qa_profile || { qa_bad "not in the QA profile"; qa_done; }
id="$(qa_profile_id)"; pid="$(ui_pid)"
worn() { remote "nuubos-themectl selected $id" </dev/null | tr '\n' ' '; }
is() { local i; for i in $(seq 1 12); do [[ " $(worn)" == *" id=$1 "* ]] && return 0; sleep 0.5; done; return 1; }
[ "$(ui_ctx)" = home ] || qa_skip "Home is not on screen (context $(ui_ctx))"
qa_restore 'pkill -f "uinput-nav [@]"; pkill -f "sleep 10000[0]"; rm -f /tmp/qa-nav; true'
ui_pad_start   # with nuubOS's own theme, the user's put back at the end
check "nuubOS's theme worn at the start ($(worn))" is nuubos
gallery() { ui_press S 300; sleep 1; ui_press UUUUUUUUA 150; ui_press DDA 250; sleep 1.5; }
gallery; ui_shot gallery
ui_press D 300; sleep 0.8; ui_shot gallery-color
n="$(ui_shot_pixels gallery-color gallery)"
check "Down shows another colour ($n pixels change)" test "${n:-0}" -gt 500
ui_press A; sleep 1
check "A wears it ($(worn))" bash -c "! [[ ' $(worn)' == *' id=nuubos '* ]]"
sleep 2
ui_press A 300; sleep 1.5; ui_press U 300; sleep 0.8; ui_press A; sleep 1
check "Up and A: nuubOS's own colour again ($(worn))" is nuubos
ui_press BBB 400
for _ in $(seq 1 10); do [ "$(ui_ctx)" = home ] && break; sleep 0.5; done
check "back on Home" test "$(ui_ctx)" = home
ui_pad_stop
check "Home never restarted" test "$(ui_pid)" = "$pid"
qa_done
