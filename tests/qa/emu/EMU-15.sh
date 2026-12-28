# title: Dreamcast standalone: every button of the console reaches the game, states save and load while it runs, pause and quit (QA profile)
# level: nightly
# layer: D
# needs: qa-profile evdev-press
# timeout: 120
# covers: system:dreamcast
# EMU-12 reads RetroArch's log; the standalone Flycast says in the diagnostic
# mode's log what the first controller sends (nuubos_control.cpp logPad).
qa_needs evdev-press
qa_require_idle
qa_in_qa_profile || { qa_bad "not in the QA profile"; qa_done; }
active=/run/nuubos/diagnostics/active
log=/run/nuubos/diagnostics/retroarch.log
remote "[ ! -e $active ]" || qa_skip "diagnostic mode is on"
id="$(remote "nuubos-libraryctl games system:dreamcast" | sed -n 's/^game=//p' | head -n1 | cut -f1)"
[ -n "$id" ] || qa_skip "no Dreamcast game on the console"
# The profile's Dreamcast states step aside: the slots go round, a test's
# save and quit would take the place of one of them.
sdir="/userdata/users/$(qa_profile_id)/states/dreamcast"
remote "mkdir -p /run/nuubos/diagnostics; touch $active; : > $log; [ -d $sdir.kept ] || { mkdir -p $sdir; mv $sdir $sdir.kept; }; mkdir -p $sdir"
qa_restore "rm -f $active; nuubos-emuctl game-reset $id >/dev/null; [ -d $sdir.kept ] && rm -rf $sdir && mv $sdir.kept $sdir"
remote "nuubos-emuctl game-set $id dreamcast core flycast_standalone" >/dev/null
check "launch" test "$(remote "nuubos-emuctl launch $id new")" = OK || qa_done
for _ in $(seq 1 20); do [ "$(remote 'nuubos-emuctl status' | kv state)" = running ] && break; sleep 1; done
sleep 4
check "the standalone Flycast runs it" test "$(remote 'nuubos-emuctl status' | kv core)" = flycast_standalone
# The console's button (evdev code), then what the Dreamcast sees: buttons and
# triggers, the same as with the libretro core (tests/qa/expect/pad-map.txt).
# Held for half a second: while it loads a scene the game stands still for up
# to 0.4 s ("nuubos: stood still" in the same log) and a short press is lost.
# L and R are the C and Z of the arcade pads, which few games know.
for k in B:304:0004_0000 A:305:0002_0000 X:307:0200_0000 Y:308:0400_0000 Start:315:0008_0000 \
         Up:544:0010_0000 Down:545:0020_0000 Left:546:0040_0000 Right:547:0080_0000 \
         L2:312:0000_ff00 R2:313:0000_00ff Select:314:none L:310:0100_0000 R:311:0001_0000; do
    IFS=: read -r name code want <<<"$k"
    # Lost while the log says the game stood still: once more. Without a stall, no second try.
    for _ in 1 2; do
        out="$(remote ": > $log; /tmp/evdev-press gpio-keys-gamepad $code 500 >/dev/null 2>&1; sleep 0.4; grep -a '^nuubos: ' $log")"
        got="$(grep -a '^nuubos: pad' <<<"$out" | grep -v 'pad 0000 0000' | head -n1)"
        [ -z "$got" ] && [ "$want" != none ] && grep -q 'stood still' <<<"$out" || break
        qa_log "$name: the game stood still, pressed again"
    done
    got="${got#nuubos: pad }"; got="${got/ /_}"
    check "$name is ${got:-none}" test "${got:-none}" = "$want"
done
# States behind the running game (written behind it, 1-3 s to be on the card).
check "save state" test "$(remote 'nuubos-emuctl save')" = OK
for _ in $(seq 1 10); do
    sleep 1
    f="$(remote "find $sdir -name '*.state*' ! -name '*.png' ! -name '*.tmp' | head -n1")"
    [ -n "$f" ] && break
done
sleep 1
check "the state is the standalone's" test "$(remote "head -c 8 \"$f\"")" = FLYSAVE1
check "with its picture" remote "[ -s \"$f.png\" ]"
check "load state" test "$(remote 'nuubos-emuctl load')" = OK
sleep 2
check "running after the load" test "$(remote 'nuubos-emuctl status' | kv state)" = running
remote 'nuubos-emuctl quit' >/dev/null
for _ in $(seq 1 15); do qa_idle && break; sleep 1; done
check "back to idle" qa_idle
qa_done
