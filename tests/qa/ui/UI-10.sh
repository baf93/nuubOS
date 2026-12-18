# title: Screenshot chord: Menu + L2 on Home and over the Quick Menu saves the screen as a PNG in the profile's screenshots folder, the menu does not toggle, Menu alone still opens and closes it; in a game RetroArch takes it
# level: nightly
# layer: D
# timeout: 180
# needs: qa-profile uinput-nav qa-sock
qa_needs uinput-nav qa-sock
qa_require_idle
qa_in_qa_profile || { qa_bad "not in the QA profile"; qa_done; }
for _ in $(seq 1 10); do [ "$(ui_ctx)" = home ] && break; sleep 1; done
[ "$(ui_ctx)" = home ] || qa_skip "Home is not on screen (context $(ui_ctx))"
dir="/userdata/users/$(qa_profile_id)/screenshots"
menu() { qsock inputd STATUS | sed -n 's/^menu_open=//p'; }
wmenu() { for _ in $(seq 1 "$2"); do [ "$(menu)" = "$1" ] && return 0; sleep 0.5; done; return 1; }
shots() { remote "ls $dir/nuubOS-*.png 2>/dev/null | wc -l"; }
wshots() { for _ in $(seq 1 10); do [ "$(shots)" -ge "$1" ] && return 0; sleep 0.5; done; return 1; }
png_ok() { remote "f=\$(ls -t $dir/nuubOS-*.png | head -1); [ \$(wc -c < \"\$f\") -gt 10000 ] && head -c 8 \"\$f\" | od -An -tx1 | tr -d ' \n'" | grep -qx 89504e470d0a1a0a; }
n0="$(shots)"
ui_pad_start
qa_restore 'pkill -f "uinput-nav [@]"; pkill -f "sleep 10000[0]"; rm -f /tmp/qa-nav; true'
ui_press P
check "Menu + L2 on Home saves a screenshot" wshots $((n0 + 1))
check "it is a PNG of the screen" png_ok
check "the Quick Menu did not open" test "$(menu)" = 0
ui_press M
check "Menu alone still opens the Quick Menu" wmenu 1 6
sleep 1.2
ui_press P
check "Menu + L2 over the Quick Menu saves another one" wshots $((n0 + 2))
check "the Quick Menu stayed open" test "$(menu)" = 1
ui_press M
check "Menu alone closes it" wmenu 0 6
check "back on Home" test "$(ui_ctx)" = home
# In a game the chord goes to emud (SCREENSHOTS OWN): RetroArch's own
# picture of the game, not nuubos-screenshot's nuubOS-*.png.
sys="${QA_EMU_SMOKE%% *}"
game="$(remote "nuubos-libraryctl games system:$sys" | sed -n 's/^game=//p' | head -n1 | cut -f1)"
if [ -n "$game" ]; then
    st() { remote 'nuubos-emuctl status' | sed -n "s/^$1=//p"; }
    wst() { for _ in $(seq 1 "$2"); do [ "$(st state)" = "$1" ] && return 0; sleep 1; done; return 1; }
    all() { remote "ls $dir/*.png 2>/dev/null | wc -l"; }
    wall() { for _ in $(seq 1 10); do [ "$(all)" -ge "$1" ] && return 0; sleep 0.5; done; return 1; }
    qa_restore 'nuubos-emuctl status | grep -qx state=idle || nuubos-emuctl quit; true'
    remote "nuubos-emuctl launch $game new" >/dev/null
    check "game running" wst running 25
    sleep 3
    a0="$(all)"; n1="$(shots)"
    ui_press P
    check "Menu + L2 in a game saves RetroArch's screenshot" wall $((a0 + 1))
    check "not nuubos-screenshot's" test "$(shots)" = "$n1"
    check "the game kept running" test "$(st state)" = running
    remote 'nuubos-emuctl quit' >/dev/null
    check "quit back to idle" wst idle 20
fi
ui_pad_stop
qa_done
