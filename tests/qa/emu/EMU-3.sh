# title: In-game operations: pause/resume, slots, save/load state, fast forward, reset, screenshot, states list
# level: rc
# layer: D
# needs: qa-profile
# timeout: 240
# covers: daemon:emud:PAUSE daemon:emud:RESUME daemon:emud:SLOT daemon:emud:SAVE_STATE daemon:emud:LOAD_STATE daemon:emud:FAST_FORWARD daemon:emud:RESET daemon:emud:SCREENSHOT daemon:emud:STATES daemon:emud:SETTINGS daemon:emud:SYSTEM_SETTINGS
qa_require_idle
check "performance overlay on in the QA profile (emud measures fps only then)" qa_emu_overlay_on || qa_done
sys="${QA_EMU_SMOKE%% *}"
game="$(remote "nuubos-libraryctl games system:$sys" | sed -n 's/^game=//p' | head -n1 | cut -f1)"
[ -n "$game" ] || qa_skip "no $sys game on this console"
st() { remote 'nuubos-emuctl status'; }
waitkv() {  # waitkv KEY VALUE SECONDS
    for _ in $(seq 1 "$3"); do [ "$(st | kv "$1")" = "$2" ] && return 0; sleep 1; done; return 1
}
remote "nuubos-emuctl launch $game new" >/dev/null
check "running" waitkv state running 25
sleep 3
remote 'nuubos-emuctl pause' >/dev/null;  check "pause" waitkv paused 1 5
remote 'nuubos-emuctl resume' >/dev/null; check "resume" waitkv paused 0 5
remote 'nuubos-emuctl slot 3' >/dev/null; check "slot 3" waitkv slot 3 5
remote 'nuubos-emuctl save' >/dev/null;   sleep 2
check "state in slot 3 listed" bash -c "remote 'nuubos-emuctl states' | grep -qE '(^|[^0-9])3([^0-9]|$)'"
remote 'nuubos-emuctl load' >/dev/null;   check "load keeps the game running" waitkv state running 5
remote 'nuubos-emuctl fast-forward' >/dev/null; check "fast forward on" waitkv fast_forward 1 5
remote 'nuubos-emuctl fast-forward' >/dev/null; check "fast forward off" waitkv fast_forward 0 5
remote 'nuubos-emuctl reset' >/dev/null;  check "reset keeps running" waitkv state running 5
check "screenshot command answers" bash -c "remote 'nuubos-emuctl screenshot' | grep -q '^OK'"
check "settings readable" bash -c "remote 'nuubos-emuctl settings' | grep -q '='"
check "system settings readable" bash -c "remote 'nuubos-emuctl system-settings $sys' | grep -q '='"
remote 'nuubos-emuctl quit' >/dev/null
check "quit back to idle" waitkv state idle 20
qa_done
