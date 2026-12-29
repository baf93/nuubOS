# title: Files: L1/R1 move a screen of rows, stop at the ends, show the position chip; nothing is opened or changed
# level: nightly
# layer: D
# timeout: 180
# needs: qa-profile uinput-nav drm-grab
# Discord 1580621582047379516 (TraceFractal): long folders had only Up/Down.
# Every app's list pages through routed() now; Files is the longest one.
# Only looks at Internal Storage: no A on an entry, no file is touched.
qa_needs uinput-nav drm-grab
qa_require_idle
qa_in_qa_profile || { qa_bad "not in the QA profile"; qa_done; }
for _ in $(seq 1 10); do [ "$(ui_ctx)" = home ] && break; sleep 1; done
[ "$(ui_ctx)" = home ] || qa_skip "Home is not on screen (context $(ui_ctx))"
pid0="$(ui_pid)"
at="$(remote 'nuubos-libraryctl status' </dev/null | sed -n 's/^app=\([^	]*\).*/\1/p' | grep -nx files | cut -d: -f1)"
[ -n "$at" ] || qa_skip "no Files application on this Home"
wrap0="$(remote 'nuubos-libraryctl status' </dev/null | kv wrap_rows)"
qa_restore "nuubos-libraryctl wrap-rows ${wrap0:-1} >/dev/null; true"
remote 'nuubos-libraryctl wrap-rows 0' >/dev/null
ui_pad_start
qa_restore 'pkill -f "uinput-nav [@]"; pkill -f "sleep 10000[0]"; rm -f /tmp/qa-nav; true'
qa_restore 'nuubos-emuctl status | grep -q "^state=running" && nuubos-emuctl quit; true'
sleep 2   # the "controller connected" toast goes
# Applications is Home's last section; Files is its card number $at.
ui_press DDDDDDDDDDDDDDDDDDDD 150
ui_press LLLLLLLLLLLLLLL 150
[ "$at" -gt 1 ] && ui_press "$(printf 'R%.0s' $(seq 2 "$at"))" 200
ui_press A
if ! ui_wait_ctx settings 5; then qa_bad "Files did not open (context $(ui_ctx))"; ui_pad_stop; qa_done; fi
sleep 1; ui_shot places
ui_press A; sleep 1; ui_shot top
r="$(ui_shot_check top places)"; check "Internal Storage opens: $r" test $? = 0
list() { ui_shot_region "$1" "$2" 0 0.2 1 0.8; }
ui_press D; sleep 1.5; ui_shot one
ui_press U; sleep 1.5; ui_shot top
ui_press ']' 100; ui_shot page
n="$(list page one)"; check "R1 goes further than one Down ($n pixels differ)" test "$n" -gt 2000
sleep 2; ui_shot page2
n="$(ui_shot_region page page2 0.6 0.75 1 0.97)"; check "the position chip shows, then goes ($n pixels)" test "$n" -gt 300
ui_press '['; sleep 1.5; ui_shot back
n="$(list back top)"; check "L1 is back on the first row ($n pixels differ)" test "$n" -lt 200
ui_press '['; sleep 1.5; ui_shot stay
n="$(list stay top)"; check "L1 on the first row stays there ($n pixels differ)" test "$n" -lt 200
ui_press ']]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]' 150; sleep 1.5; ui_shot end
ui_press ']'; sleep 1.5; ui_shot end2
n="$(list end page)"; check "R1 again and again reaches the end ($n pixels differ)" test "$n" -gt 2000
n="$(list end2 end)"; check "R1 on the last row stays there ($n pixels differ)" test "$n" -lt 200
ui_press D; sleep 1.5; ui_shot round
n="$(list round top)"; check "Down on the last row still goes round ($n pixels differ from the first screen)" test "$n" -lt 200
ui_press BB 500
check "Files closes" ui_wait_ctx home 5
check "idle (nothing started)" qa_idle
ui_pad_stop
check "the UI never restarted (nuubui-home pid $pid0)" test "$(ui_pid)" = "$pid0"
qa_done
