# title: Terminal app: opens, on-screen keyboard shows and hides, closes
# level: rc
# layer: D
# timeout: 90
# covers: daemon:termd:KEYBOARD
# On the minimal stack foot ended at once, "OK" all the same: no clipboard
# (2026-12-26). So it must be drawn, and still there a moment later.
qa_require_idle
ui_shot term-home
w() { for _ in $(seq 1 "$3"); do [ "$(remote 'nuubos-termctl status' | kv "$1")" = "$2" ] && return 0; sleep 1; done; return 1; }
remote 'nuubos-termctl open' >/dev/null
check "session running" w state running 10
remote 'nuubos-termctl keyboard 1' >/dev/null; check "keyboard shown" w keyboard 1 5
r="$(ui_shot_until term-kb 6 ui_shot_check term-kb term-home)"; check "terminal and keyboard drawn: $r" test $? = 0
check "still running" w state running 1
remote 'nuubos-termctl keyboard toggle' >/dev/null; check "keyboard toggled off" w keyboard 0 5
remote 'nuubos-termctl quit' >/dev/null; check "closed, back to idle" w state idle 10
qa_done
