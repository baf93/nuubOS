# title: Settings lists: Up on the first row wraps to the last, Down on the last back to the first; R1/L1 page a screen; Connectivity shows the position chip; L2/R2 move the keyboard cursor; nothing restarts
# level: nightly
# layer: D
# timeout: 180
# needs: qa-profile uinput-nav drm-grab
# Lists wrap and page (nightly 2, Discord 2026-12-11): move_model_selection
# wraps, L1/R1 (page_prev/page_next) step a screen of visible rows. Opens the first Settings
# category, checks every move redraws the list and that paging back and
# forth lands on the same screen.
qa_needs uinput-nav drm-grab
qa_require_idle
qa_in_qa_profile || { qa_bad "not in the QA profile"; qa_done; }
for _ in $(seq 1 10); do [ "$(ui_ctx)" = home ] && break; sleep 1; done
check "Home on screen in the QA profile" test "$(ui_ctx)" = home
pid0="$(ui_pid)"
ui_pad_start
qa_restore 'pkill -f "uinput-nav [@]"; pkill -f "sleep 10000[0]"; rm -f /tmp/qa-nav; true'
qa_restore 'nuubos-emuctl status | grep -q "^state=running" && nuubos-emuctl quit; true'
sleep 2   # the "controller connected" toast goes
ui_press S
ui_wait_ctx settings 5 || { qa_bad "Start did not open Settings (context $(ui_ctx)): no A press on Home"; ui_pad_stop; qa_done; }
sleep 1
[ "$(ui_ctx)" = settings ] || { qa_bad "Settings closed again (context $(ui_ctx))"; ui_pad_stop; qa_done; }
ui_press A
ui_shot top; r="$(ui_shot_check top)"; check "first category opens: $r" test $? = 0
ui_press U
ui_shot wrapped; r="$(ui_shot_check wrapped top)"; check "Up on the first row wraps to the last: $r" test $? = 0
ui_press D
r="$(ui_shot_until back 4 ui_shot_same back top)"; ok=$?
r2="$(ui_shot_check back wrapped)"; check "Down on the last row wraps to the first: $r2" test $? = 0
check "wrapping round lands on the first screen again: $r" test $ok = 0
ui_press ']'
ui_shot paged; r="$(ui_shot_check paged top)"; check "R1 pages down: $r" test $? = 0
ui_press '['
r="$(ui_shot_until unpaged 4 ui_shot_same unpaged top)"; ok=$?
r2="$(ui_shot_check unpaged paged)"; check "L1 pages up: $r2" test $? = 0
check "L1 after R1 lands on the first screen again: $r" test $ok = 0
# The keyboard: General > Profile > Username opens it on the QA profile's
# name; L2 moves the cursor left, R2 back; B cancels (nothing is saved).
ui_press A
ui_press A
ui_shot kb0; r="$(ui_shot_check kb0 unpaged)"; check "the name keyboard opens: $r" test $? = 0
ui_press '{'
ui_shot kb1; n="$(ui_shot_pixels kb1 kb0)"; check "L2 moves the caret ($n pixels change)" test "$n" -gt 20 -a "$n" -lt 5000
ui_press '}'
ui_shot kb2; n="$(ui_shot_pixels kb2 kb0)"; check "R2 moves it back ($n pixels differ from before, antialiasing only)" test "$n" -ge 0 -a "$n" -lt 20
# North (X on a SNES layout) on the keyboard: lowercase, one capital, Caps Lock, lowercase again
# (Discord 1578817828822450206: nothing happened).
ui_press N; ui_shot kx1; n="$(ui_shot_pixels kx1 kb2)"; check "X: capitals ($n pixels change)" test "$n" -gt 300
ui_press NN; ui_shot kx3; n="$(ui_shot_pixels kx3 kb2)"; check "X twice more: lowercase again ($n pixels differ)" test "$n" -lt 20
# The position chip ("3 / 12") in a list with its own moves: Connectivity
# (user 2026-12-18: it showed only in the lists of the Settings router).
# Keyboard, Profile and General closed, then the rail's next category.
ui_press BBB 400
ui_press D
ui_press A
ui_shot conn0
ui_press D 100
ui_shot conn1
sleep 2
ui_shot conn2
n="$(ui_shot_pixels conn1 conn2)"; check "Connectivity: Down shows the position chip, it goes again ($n pixels)" test "$n" -gt 300
ui_press BBBB 400
check "back to Home (ui-context home)" ui_wait_ctx home 5
check "idle (no game started)" qa_idle
ui_pad_stop
check "the UI never restarted (nuubui-home pid $pid0)" test "$(ui_pid)" = "$pid0"
qa_log "captures: $QA_RUN/shots/"
qa_done
