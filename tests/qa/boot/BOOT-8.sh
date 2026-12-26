# title: A start with "choose the profile": the picker is drawn, Back does not skip it, the chosen profile opens
# level: nightly
# layer: D
# needs: reboot-ok qa-profile uinput-nav
# changes: qa-profile
# timeout: 150
ui_direct || qa_skip "the UI runs on labwc (nuubos-ui-direct on, then restart)"
qa_needs reboot-ok uinput-nav
qa_require_idle
qa_in_qa_profile || { qa_bad "not in the QA profile"; qa_done; }
qa="$(qa_profile_id)"; was="$(kv mode < "$QA_RUN/qa-profile")"
# Whatever happens: the login mode as it was and nobody left at the picker.
qa_restore "pkill -f 'uinput-nav [@]'; pkill -f 'sleep 10000[0]'; rm -f /tmp/qa-nav; nuubos-usersctl set-login-mode ${was:-default} >/dev/null; nuubos-usersctl status | grep -q '^active=.' || nuubos-usersctl activate $qa >/dev/null"
status() { remote 'nuubos-usersctl status'; }

remote 'cp /tmp/uinput-nav /userdata/.qa-uinput-nav; nuubos-usersctl set-login-mode select >/dev/null; sync'
qa_restore 'rm -f /userdata/.qa-uinput-nav'
boot="$(remote 'cat /proc/sys/kernel/random/boot_id')"
remote 'reboot' >/dev/null 2>&1
for _ in $(seq 1 60); do
    now="$(remote '[ -e /run/nuubos/ui-ready ] && cat /proc/sys/kernel/random/boot_id' 2>/dev/null)"
    [ -n "$now" ] && [ "$now" != "$boot" ] && break; sleep 1
done
check "the console started again" test -n "$now" -a "$now" != "$boot"
remote 'mv /userdata/.qa-uinput-nav /tmp/uinput-nav'
check "the picker is what it shows" ui_wait_ctx user-picker 10
check "nobody is signed in yet" test -z "$(status | kv active)"
QA_THEME_KEEP=1 ui_pad_start
ui_shot b8pick; r="$(ui_shot_check b8pick)"; check "drawn: $r" test $? = 0
ui_press B; sleep 1
check "Back does not skip it" test "$(ui_ctx)/$(status | kv active)" = user-picker/
# The profile used last has the focus: here the QA profile, set by the runner.
check "the QA profile was the last one" test "$(status | kv last_user)" = "$qa"
ui_press A
check "Home opens" ui_wait_ctx home 10
check "in the chosen profile" test "$(status | kv active)" = "$qa"
sleep 2; ui_shot b8home; r="$(ui_shot_check b8home b8pick)"; check "Home is drawn: $r" test $? = 0
qa_done
