# title: Minimal stack that keeps crashing: labwc takes over in the same boot, and the way back
# level: rc
# layer: D
# needs: qa-profile
# timeout: 150
# Three kills of Home, as a crash loop. The UI goes dark for a few seconds.
ui_direct || qa_skip "the UI runs on labwc (nuubos-ui-direct on, then restart)"
qa_require_idle
qa_restore 'nuubos-ui-direct running || { nuubos-ui-direct on; /etc/init.d/S50nuubos-ui stop; /etc/init.d/S50nuubos-ui start; } </dev/null >/dev/null 2>&1; true'
qa_touched "Home stopped three times on purpose; labwc for a moment, then the minimal stack again"
wready() { for _ in $(seq 1 "$1"); do remote '[ -e /run/nuubos/ui-ready ]' && return 0; sleep 1; done; return 1; }
for n in 1 2 3; do
    old="$(ui_pid)"; remote "kill -9 $old"
    for _ in $(seq 1 20); do new="$(ui_pid)"; [ -n "$new" ] && [ "$new" != "$old" ] && break; sleep 0.5; done
    check "kill $n: Home is started again" test -n "$new" -a "$new" != "$old"
    sleep 2
done
for _ in $(seq 1 20); do remote 'pidof labwc >/dev/null' && break; sleep 1; done
check "labwc runs" remote 'pidof labwc >/dev/null'
check "Home on labwc" wready 40
check "not in safe mode" remote '[ ! -e /state/recovery/safe-mode ]'
check "the reason is written down" remote 'tail -n 3 /state/recovery/history.log | grep -q "ui-direct fallback=labwc reason=crash"'
check "RetroArch may delay its frames again" remote '[ ! -e /run/nuubos/wayland-runtime/late-frames ]'
remote 'nuubos-ui-direct on; { /etc/init.d/S50nuubos-ui stop; /etc/init.d/S50nuubos-ui start; } </dev/null >/dev/null 2>&1'
check "back without labwc" wready 40
check "no labwc" bash -c "! remote 'pidof labwc'"
sleep 22
check "a good start clears the count" test "$(remote 'nuubos-ui-direct status' | kv tries)" = 0
qa_done
