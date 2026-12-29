# title: One keyboard: X, Y, L2/R2, Start and B do the same in Find a Game, Game Details > Rename and the profile name
# level: nightly
# layer: D
# timeout: 180
# needs: qa-profile uinput-nav drm-grab
# User, 2026-12-28: X gave capitals on one page and did nothing on the next
# (setup, Game Details, Moonlight), Start did nothing in Find a Game. Every
# page goes through the same keyboard now: the same checks run in each.
# Nothing is saved: B closes, Find's Start only filters.
qa_needs uinput-nav drm-grab
qa_require_idle
qa_in_qa_profile || { qa_bad "not in the QA profile"; qa_done; }
for _ in $(seq 1 10); do [ "$(ui_ctx)" = home ] && break; sleep 1; done
[ "$(ui_ctx)" = home ] || qa_skip "Home is not on screen (context $(ui_ctx))"
pid0="$(ui_pid)"
ui_pad_start
qa_restore 'pkill -f "uinput-nav [@]"; pkill -f "sleep 10000[0]"; rm -f /tmp/qa-nav; true'
qa_restore 'nuubos-emuctl status | grep -q "^state=running" && nuubos-emuctl quit; true'
sleep 2   # the "controller connected" toast goes
px() { ui_shot "$1"; ui_shot_pixels "$1" "$2"; }
# The buttons on an open keyboard, its picture in $1-0.
keyboard_buttons() {
    local p="$1" n
    n="$(px "$p-x" "$p-0")"; check "$2: nothing changes by itself ($n pixels)" test "$n" -lt 20
    ui_press N; n="$(px "$p-x1" "$p-0")"; check "$2: X gives capitals ($n pixels change)" test "$n" -gt 300
    ui_press N; n="$(px "$p-x2" "$p-x1")"; check "$2: X again is Caps Lock ($n pixels change)" test "$n" -gt 20
    ui_press N; n="$(px "$p-x3" "$p-0")"; check "$2: X a third time, small letters again ($n pixels differ)" test "$n" -lt 20
    ui_press A; n="$(px "$p-a" "$p-0")"; check "$2: A types the letter ($n pixels change)" test "$n" -gt 20
    ui_press '{'; n="$(px "$p-l" "$p-a")"; check "$2: L2 moves the cursor ($n pixels change)" test "$n" -gt 20 -a "$n" -lt 5000
    ui_press '}'; n="$(px "$p-r" "$p-a")"; check "$2: R2 moves it back ($n pixels differ)" test "$n" -lt 20
    ui_press W; n="$(px "$p-y" "$p-0")"; check "$2: Y deletes the letter ($n pixels differ)" test "$n" -lt 20
}
# The hints after a change of user: Swap Confirm/Back is each user's own, and
# Home kept showing the last user's buttons (2026-12-28).
hints() { remote 'echo $(for a in menu_confirm menu_back face_north face_west; do nuubos-inputctl bind get $a; done) = $(cat /state/cache/ui-warm/hints)' </dev/null; }
h="$(hints)"; check "the hints show this user's buttons ($h)" test "${h% = *}" = "${h#* = }"
# Find a Game.
ui_press E; sleep 1; ui_shot find
ui_press A; sleep 0.5; ui_shot f-0
r="$(ui_shot_check f-0 find)"; check "Find a Game: the keyboard opens: $r" test $? = 0
keyboard_buttons f "Find a Game"
ui_press S; sleep 0.5; ui_shot find2
r="$(ui_shot_same find2 find)"; check "Find a Game: Start is Done, the keyboard closes: $r" test $? = 0
ui_press B
check "Find a Game closes" ui_wait_ctx home 5
# Settings > General > Profile > Username.
ui_press S; ui_wait_ctx settings 5; sleep 1
ui_press AAA 500; sleep 0.5; ui_shot n-0
keyboard_buttons n "Profile name"
ui_press BBBBB 400
check "Settings closes" ui_wait_ctx home 5
# Game Details > Options > Rename, the third entry.
ui_press N; ui_wait_ctx settings 5; sleep 1; ui_shot details
ui_press RRRRRRRRRR 200; ui_press A; sleep 0.5; ui_shot options
ui_press DD 300; ui_press A; sleep 0.5; ui_shot g-0
r="$(ui_shot_check g-0 options)"; check "Game Details: Rename opens the keyboard: $r" test $? = 0
keyboard_buttons g "Rename"
ui_press BBBB 400
check "back to Home" ui_wait_ctx home 5
check "idle (no game started)" qa_idle
ui_pad_stop
check "the UI never restarted (nuubui-home pid $pid0)" test "$(ui_pid)" = "$pid0"
qa_log "captures: $QA_RUN/shots/"
qa_done
