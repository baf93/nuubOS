# title: Web Administration right after a restart: every topic answers within the budget (audio timed out 40 s after boot on RC6, 2026-11-30)
# level: rc
# layer: D
# needs: reboot-ok
# timeout: 300
qa_needs reboot-ok
qa_require_idle
check "Web Administration running" web_on
remote 'reboot' >/dev/null 2>&1
sleep 10
for _ in $(seq 1 60); do remote true 2>/dev/null && break; sleep 2; done
up() { remote 'cut -d" " -f1 /proc/uptime' | cut -d. -f1; }
qa_log "console back, uptime $(up)s"
for _ in $(seq 1 60); do [ "$(remote 'nuubos-remotectl status' | kv running_web)" = 1 ] && break; sleep 1; done
check "sign-in right after boot" web_login
for t in audio system wifi bluetooth library emu; do
    ok_at=""
    for _ in $(seq 1 ${QA_WEB_BOOT_BUDGET:-30}); do
        code="$(web_curl "/api/get?t=$t" -o /dev/null -w '%{http_code}')"
        [ "$code" = 200 ] && { ok_at="$(up)"; break; }
        sleep 1
    done
    check "topic $t answers ${ok_at:+at uptime ${ok_at}s}${ok_at:-: still failing}" test -n "$ok_at"
done
qa_done
