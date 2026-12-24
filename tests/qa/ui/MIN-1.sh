# title: Minimal stack at Home: one process on the display, no labwc or Mesa, memory budget, quiet at rest, the menu's plane goes away
# level: nightly
# layer: D
# needs: qa-profile uinput-nav qa-sock
# timeout: 120
# docs/dev/minimal-stack.md. Skipped on labwc.
ui_direct || qa_skip "the UI runs on labwc (nuubos-ui-direct on, then restart)"
qa_needs uinput-nav qa-sock
qa_require_idle
qa_in_qa_profile || { qa_bad "not in the QA profile"; qa_done; }
ui_wait_ctx home 10 || qa_skip "Home is not on screen (context $(ui_ctx))"
pid="$(ui_pid)"
check "one nuubUI ($pid)" test "$(wc -w <<<"$pid")" = 1
check "no labwc, no Quick Menu process" bash -c "! remote 'pidof labwc nuubos-quick-menu'"
check "the game's Wayland socket is there" remote '[ -S /run/nuubos/wayland-runtime/wayland-0 ]'
check "emud is told not to delay frames itself" remote '[ -e /run/nuubos/wayland-runtime/late-frames ]'
check "no 3D driver loaded" bash -c "! remote 'grep -qE \"libgallium|libEGL|libvulkan\" /proc/$pid/maps'"
check "no failed start counted" test "$(remote 'nuubos-ui-direct status' | kv tries)" = 0
own="$(remote "awk '/^(Anonymous|Swap):/{s+=\$2} END{print int(s/1024)}' /proc/$pid/smaps_rollup")"
check "own memory at Home: $own MB (at most ${QA_DIRECT_HOME_MB:-40})" test "$own" -le "${QA_DIRECT_HOME_MB:-40}"
switches() { remote "cat /proc/$pid/task/*/status 2>/dev/null | awk '/ctxt_switches/{s+=\$2} END{print s}'"; }
a="$(switches)"; sleep 10; b="$(switches)"; rest=$(( (b - a) / 10 ))
check "at rest: $rest wakeups a second (at most ${QA_DIRECT_WAKES:-15})" test "$rest" -le "${QA_DIRECT_WAKES:-15}"
remote 'grep -q debugfs /proc/mounts || mount -t debugfs none /sys/kernel/debug'
planes() { remote "grep -c '^.fb=[1-9]' /sys/kernel/debug/dri/0/state"; }
wplanes() { for _ in $(seq 1 "$2"); do [ "$(planes)" = "$1" ] && return 0; sleep 1; done; return 1; }
check "Home alone uses one plane" wplanes 1 8
ui_pad_start
qa_restore 'pkill -f "uinput-nav [@]"; pkill -f "sleep 10000[0]"; rm -f /tmp/qa-nav; true'
ui_shot min_home; ui_press M
check "the menu takes a second plane" wplanes 2 4
ui_shot min_menu; r="$(ui_shot_check min_menu min_home)"; check "Home and menu together in a screenshot: $r" test $? = 0
ui_press M
check "the menu's plane is off again" wplanes 1 8
ui_pad_stop
check "same process at the end" test "$(ui_pid)" = "$pid"
qa_done
