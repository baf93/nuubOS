# title: The Quick Menu before the services are up: in the user's language, and a Restart chosen there is not lost
# level: nightly
# layer: D
# needs: reboot-ok qa-profile uinput-nav qa-sock
# changes: qa-profile
# timeout: 150
# Home is there about 3 s before the services: Restart from the Quick Menu in
# that time showed "Restart" and nothing followed (user, 2026-12-26).
ui_direct || qa_skip "the UI runs on labwc (nuubos-ui-direct on, then restart)"
qa_needs reboot-ok uinput-nav qa-sock
qa_require_idle
qa_in_qa_profile || { qa_bad "not in the QA profile"; qa_done; }
qa_restore 'pkill -f "uinput-nav [@]"; pkill -f "sleep 10000[0]"; rm -f /tmp/qa-nav; pidof nuubos-systemd >/dev/null || /etc/init.d/S49nuubos-system start >/dev/null 2>&1; pidof nuubos-localizationd >/dev/null || /etc/init.d/S48nuubos-localization start >/dev/null 2>&1'
lang="$(qsock localizationd STATUS | kv language)"
ui_pad_start
boot="$(remote 'cat /proc/sys/kernel/random/boot_id')"
remote '/etc/init.d/S49nuubos-system stop >/dev/null 2>&1; /etc/init.d/S48nuubos-localization stop >/dev/null 2>&1; rm -f /run/nuubos/leaving-shown; pidof nuubos-systemd'
check "the service is not there" test -z "$(remote 'pidof nuubos-systemd')"
# Menu, two up from the top = Restart, pressed twice.
ui_press M; sleep 0.5; ui_press UUAA
check "the closing picture is shown" remote 'test -e /run/nuubos/leaving-shown'
want="$(cd "$REPO/tools/splash-check" && python3 -c "
import words
d = dict(l.split('=', 1) for l in open(words.LANGS / '$lang.lang', encoding='utf-8').read().splitlines() if '=' in l)
y, g = words.grid(words.word(d['190'])); print(y, len(g[0])); print('\n'.join(g))")"
check "in the profile's language ($lang)" test "$(remote 'cat /run/nuubos/leaving-word')" = "$want"
sleep 3
check "it waits" test "$(remote 'cat /proc/sys/kernel/random/boot_id')" = "$boot"
remote '/etc/init.d/S49nuubos-system start' >/dev/null 2>&1
for _ in $(seq 1 60); do
    now="$(remote '[ -e /run/nuubos/ui-ready ] && cat /proc/sys/kernel/random/boot_id' 2>/dev/null)"
    [ -n "$now" ] && [ "$now" != "$boot" ] && break; sleep 1
done
check "then the console restarts" test -n "$now" -a "$now" != "$boot"
# A start makes the default profile the active one: the next tests need QA's.
for _ in $(seq 1 15); do remote "nuubos-usersctl activate $(qa_profile_id)" >/dev/null 2>&1 && qa_in_qa_profile && break; sleep 1; done
check "the QA profile is back" qa_in_qa_profile
qa_done
