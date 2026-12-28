# title: Continue Last Game at Start: the game a Power Off closed opens by itself at the next start, a button on Home keeps Home, a restart opens nothing
# level: nightly
# layer: D
# needs: reboot-ok qa-profile uinput-nav
# changes: qa-profile
# timeout: 240
# covers: daemon:emud:LAST_GAME daemon:emud:PRE_POWER
# Power Off as nuubos-emud sees it (PRE_POWER poweroff), then a restart: nobody
# is there to press the power button.
qa_needs reboot-ok uinput-nav
qa_require_idle
qa_in_qa_profile || { qa_bad "not in the QA profile"; qa_done; }
qa="$(qa_profile_id)"
[ "$(remote 'nuubos-usersctl status' | kv login_mode)" = default ] || qa_skip "the console asks who plays"
def="$(remote 'nuubos-usersctl status' | kv default_user)"
old="$(remote 'nuubos-emuctl settings' | kv resume_at_start)"
[ -n "$old" ] || { qa_bad "emud does not know resume_at_start"; qa_done; }
qa_restore "killall -9 retroarch 2>/dev/null; rm -f /state/cache/last-game /userdata/.qa-uinput-nav; nuubos-emuctl set resume_at_start $old >/dev/null; nuubos-usersctl set-default $def >/dev/null; sync"
qa_touched "the QA profile was the start profile for three restarts, back to the one before"
id=""
for sys in gba snes gb gbc nes; do
    id="$(remote "nuubos-libraryctl games system:$sys" | sed -n 's/^game=//p' | head -n1 | cut -f1)"
    [ -n "$id" ] && break
done
[ -n "$id" ] || qa_skip "no small game on this console"
remote "cp /tmp/uinput-nav /userdata/.qa-uinput-nav; nuubos-usersctl set-default $qa >/dev/null; nuubos-emuctl set resume_at_start 1 >/dev/null; sync"
state() { remote 'nuubos-emuctl status' | kv state; }
game() { remote 'nuubos-emuctl status' | kv game | cut -f1; }
# play_and_close ACTION: a game, then the lifecycle hook that ends it
play_and_close() {
    remote "nuubos-emuctl launch $id new" >/dev/null
    for _ in $(seq 1 20); do [ "$(state)" = running ] && break; sleep 0.5; done
    sleep 3; remote "nuubos-emuctl pre-power $1" >/dev/null
    check "$1: the game is closed" test "$(state)" = idle
}
# start_again [COMMAND]: restart; COMMAND runs as soon as the console answers
start_again() {
    boot="$(remote 'cat /proc/sys/kernel/random/boot_id')"; now=""
    remote 'reboot' >/dev/null 2>&1
    for _ in $(seq 1 60); do
        now="$(remote "[ -e /run/nuubos/ui-ready ] && cat /proc/sys/kernel/random/boot_id && { ${1:-true}
 } >/dev/null 2>&1" 2>/dev/null | head -n1)"
        [ -n "$now" ] && [ "$now" != "$boot" ] && break; sleep 0.5
    done
    check "the console started again" test -n "$now" -a "$now" != "$boot"
}
play_and_close poweroff
check "the game is kept for the next start" remote "grep -q '$id' /state/cache/last-game"
start_again
for _ in $(seq 1 50); do [ "$(state)" = running ] && break; sleep 0.5; done
check "the game opens by itself" test "$(state)/$(game)" = "running/$id"
qa_log "running $(remote 'cut -d. -f1 /proc/uptime') s after the start"
check "good for one start" remote '! test -e /state/cache/last-game'
play_and_close restart
start_again; sleep 12
check "after a restart Home stays" test "$(state)" = idle
# The button before the game: the file is put there by hand, the press comes
# with the first answer of the console.
remote "printf '%s\t%s\n' $qa $id > /state/cache/last-game; sync"
# (setsid: the pad outlives the connection)
start_again 'setsid /userdata/.qa-uinput-nav RLRLRLRLRL 300 1 </dev/null &'
sleep 12
st="$(state)"
if remote 'grep -q "last game not opened" /run/nuubos/*.log'; then
    check "a button pressed at the start keeps Home" test "$st" = idle
else
    qa_log "the press came after the game: nothing to say (state $st)"
fi
qa_done
