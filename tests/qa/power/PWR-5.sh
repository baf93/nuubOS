# title: Quick Menu on Sleep: a sleep during a game opens the Quick Menu, the game waits paused at the wake
# level: nightly
# layer: D
# needs: sleep-ok qa-profile
# timeout: 240
# covers: daemon:emud:PRE_POWER daemon:inputd:MENU_SHOW daemon:emud:SLOT
qa_needs sleep-ok
qa_require_idle
# HyperSleep wakes only with the power button: off for the RTC wake.
hs="$(remote 'nuubos-systemctl status' | kv hypersleep)"
if [ "$hs" = 1 ]; then
    remote 'nuubos-systemctl set-hypersleep 0' >/dev/null
    qa_restore 'nuubos-systemctl set-hypersleep 1'
    qa_touched "HyperSleep turned off for the RTC-wake sleep, on again after"
fi
old="$(remote 'nuubos-emuctl settings' | kv menu_on_sleep)"
check "emud knows Quick Menu on Sleep (got '${old}')" test -n "$old"
[ -n "$old" ] || qa_done
remote 'nuubos-emuctl set menu_on_sleep 1' >/dev/null
qa_restore "nuubos-emuctl set menu_on_sleep ${old}"
id=""
for sys in gba snes gb gbc nes; do
    id="$(remote "nuubos-libraryctl games system:$sys" | sed -n 's/^game=//p' | head -n1 | cut -f1)"
    [ -n "$id" ] && break
done
[ -n "$id" ] || qa_skip "no small game on this console"
qa_restore "killall -9 retroarch 2>/dev/null; true"
check "game launched" bash -c "[ \"\$(remote 'nuubos-emuctl launch $id new')\" = OK ]"
for _ in $(seq 1 20); do [ "$(remote 'nuubos-emuctl status' | kv state)" = running ] && break; sleep 1; done
sleep 4
check "game running, Quick Menu closed" bash -c "remote 'nuubos-inputctl status' | grep -qx 'menu_open=0'"
remote 'echo 0 > /sys/class/rtc/rtc1/wakealarm; echo +20 > /sys/class/rtc/rtc1/wakealarm; (sleep 1; nuubos-systemctl sleep) >/dev/null 2>&1 &' </dev/null
asleep=0
for _ in $(seq 1 20); do sleep 1; timeout 3 "${NUUBOS_QA_SSH:-ssh}" -o ConnectTimeout=2 -o ControlPath=none "$QA_TARGET" true 2>/dev/null || { asleep=1; break; }; done
back=0
for _ in $(seq 1 30); do remote true 2>/dev/null && { back=1; break; }; sleep 2; done
check "console slept" test "$asleep" = 1
check "back after the RTC alarm" test "$back" = 1
[ "$back" = 1 ] || { qa_bad "console did not wake: press the power button"; qa_done; }
sleep 2
st="$(remote 'nuubos-inputctl status; nuubos-emuctl status')"
check "after the wake the Quick Menu is open over the paused game" bash -c "grep -qx 'menu_open=1' <<<\"\$1\" && grep -qx 'paused=1' <<<\"\$1\" && grep -qx 'state=running' <<<\"\$1\"" _ "$st"
# GAME → State Slot (row 11): Left/Right step the slot without the list
# (Discord TraceFractal 2026-12-14). Down until the focus file says 11.
if [[ " $QA_HAVE " == *" uinput-nav "* ]]; then
    ui_pad_start
    qa_restore 'pkill -f "uinput-nav [@]"; pkill -f "sleep 10000[0]"; rm -f /tmp/qa-nav; true'
    focus() { remote 'cat /run/nuubos/quick-menu-focus 2>/dev/null' </dev/null; }
    # The focus file outlives the menu: a stale 11 would skip the Downs.
    remote 'rm -f /run/nuubos/quick-menu-focus' >/dev/null
    for _ in $(seq 1 25); do ui_press D 200; [ "$(focus)" = 11 ] && break; done
    check "Down reaches the State Slot row (focus $(focus))" test "$(focus)" = 11
    if [ "$(focus)" = 11 ]; then
        s0="$(remote 'nuubos-emuctl status' | kv slot)"
        next=$(((s0 + 1) % $(remote 'nuubos-emuctl status' | kv slots)))   # after the last one the first
        ui_press R
        s1="$(remote 'nuubos-emuctl status' | kv slot)"
        ui_press L
        s2="$(remote 'nuubos-emuctl status' | kv slot)"
        check "Right steps the slot up, Left back ($s0 -> $s1 -> $s2)" test "$s1" = "$next" -a "$s2" = "$s0"
        # Load State (row 10) steps it too (user 2026-12-19); Save is row 9.
        ui_press U
        check "Up reaches Load State (focus $(focus))" test "$(focus)" = 10
        ui_press R
        s3="$(remote 'nuubos-emuctl status' | kv slot)"
        ui_press L
        s4="$(remote 'nuubos-emuctl status' | kv slot)"
        check "on Load State too ($s0 -> $s3 -> $s4, nothing loaded)" test "$s3" = "$next" -a "$s4" = "$s0"
    fi
    # B closes the Quick Menu: it would stay open over Home after the kill.
    ui_press B
    check "B closes the Quick Menu" bash -c "sleep 1; remote 'nuubos-inputctl status' | grep -qx 'menu_open=0'"
    ui_pad_stop
fi
# Away without a quit save (QA profile, own session); the Quick Menu
# closes with the session.
remote 'killall -9 retroarch 2>/dev/null; true' >/dev/null
for _ in $(seq 1 20); do qa_idle && break; sleep 1; done
check "idle again" qa_idle
qa_done
