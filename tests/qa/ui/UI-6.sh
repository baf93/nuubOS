# title: Quick Menu SYSTEM: the Bluetooth switch turns Bluetooth off and on again (bluetoothd Powered follows); nothing restarts
# level: nightly
# layer: D
# timeout: 120
# needs: qa-profile uinput-nav qa-sock
# Wi-Fi/Bluetooth switches (nightly 2, user decision 2026-12-13). Only
# Bluetooth is switched: Wi-Fi off would cut this SSH session. Skipped while
# a Bluetooth device is connected (the user's headphones or pad). The row
# is reached with Up from the first row and A is pressed only once the
# Quick Menu's focus file says the Bluetooth row (54) has the focus.
# QA profile only: a profile with the swapped layout makes B confirm.
qa_needs uinput-nav qa-sock
qa_require_idle
qa_in_qa_profile || { qa_bad "not in the QA profile"; qa_done; }
for _ in $(seq 1 10); do [ "$(ui_ctx)" = home ] && break; sleep 1; done
[ "$(ui_ctx)" = home ] || qa_skip "Home is not on screen (context $(ui_ctx))"
bt() { remote 'dbus-send --system --print-reply --dest=org.nuubOS.Bluetooth /org/nuubOS/Bluetooth org.nuubOS.Bluetooth1.GetSnapshot' </dev/null; }
powered() { bt | sed -n 's/^ *boolean //p' | sed -n 2p; }
snap="$(bt)"
[ "$(sed -n 's/^ *boolean //p' <<<"$snap" | head -1)" = true ] || qa_skip "no Bluetooth adapter"
[ "$(sed -n 's/^ *uint32 //p' <<<"$snap" | head -1)" = 0 ] || qa_skip "a Bluetooth device is connected"
p0="$(powered)"
[ "$p0" = true ] && p1=false || p1=true
menu() { qsock inputd STATUS | sed -n 's/^menu_open=//p'; }
wmenu() { for _ in $(seq 1 "$2"); do [ "$(menu)" = "$1" ] && return 0; sleep 0.5; done; return 1; }
wpow() { for _ in $(seq 1 20); do [ "$(powered)" = "$1" ] && return 0; sleep 0.5; done; return 1; }
focus() { remote 'cat /run/nuubos/quick-menu-focus 2>/dev/null' </dev/null; }
qm0="$(remote 'pidof nuubos-quick-menu')"; home0="$(ui_pid)"
ui_pad_start
qa_restore 'pkill -f "uinput-nav [@]"; pkill -f "sleep 10000[0]"; rm -f /tmp/qa-nav; true'
qa_restore "dbus-send --system --print-reply --dest=org.nuubOS.Bluetooth /org/nuubOS/Bluetooth org.nuubOS.Bluetooth1.SetEnabled boolean:$p0 >/dev/null; true"
# The focus file outlives the menu: a stale 54 would press A on another row.
remote 'rm -f /run/nuubos/quick-menu-focus' >/dev/null
ui_press M
check "Menu key opens the Quick Menu" wmenu 1 6
for _ in $(seq 1 12); do
    ui_press U
    [ "$(focus)" = 54 ] && break
done
check "Up reaches the Bluetooth row (focus $(focus))" test "$(focus)" = 54
if [ "$(focus)" = 54 ]; then
    ui_press A
    check "A switches Bluetooth $p1" wpow "$p1"
    ui_press A
    check "A again switches it back to $p0" wpow "$p0"
fi
ui_press B
check "B closes the Quick Menu" wmenu 0 6
ui_pad_stop
check "Quick Menu process unchanged ($qm0)" test "$(remote 'pidof nuubos-quick-menu')" = "$qm0"
check "Home process unchanged ($home0)" test "$(ui_pid)" = "$home0"
qa_done
