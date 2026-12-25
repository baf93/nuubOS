# title: A TV plugged in or out during a game: its sound moves to HDMI and back, and the game never waits for good (QA profile)
# level: nightly
# layer: D
# needs: qa-profile
# timeout: 120
# 2026-12-25, docs/dev/audio.md: moving a playing stream often fails the first
# time. WirePlumber must try again (patch 0001), else the stream has no sink
# and RetroArch waits for its audio: the game is frozen. No TV needed: the
# HDMI sink is always there, only the route is moved, as audiod does.
qa_require_idle
qa_in_qa_profile || { qa_bad "not in the QA profile"; qa_done; }
route() { remote "/usr/bin/nuubos-pw-route select $1" >/dev/null; }
remote 'nuubos-pw-route find hdmi' >/dev/null || qa_skip "no HDMI sound card"
game="$(remote 'nuubos-libraryctl games system:snes; nuubos-libraryctl games system:nes' | sed -n 's/^game=//p' | head -n1 | cut -f1)"
[ -n "$game" ] || qa_skip "no SNES or NES game"
qa_restore 'nuubos-pw-route select speaker >/dev/null; kill -9 $(pidof retroarch) 2>/dev/null; true'
check "launch" test "$(remote "nuubos-emuctl launch $game new")" = OK
sleep 6
# CPU time of a second: a game that waits uses none.
runs() { test "$(remote 'p=$(pidof retroarch); a=$(awk "{print \$14+\$15}" /proc/$p/stat); sleep 1; b=$(awk "{print \$14+\$15}" /proc/$p/stat); echo $((b-a))')" -ge 5; }
check "the game runs" runs
for n in 1 2 3 4 5; do
    route hdmi; sleep 2
    check "move $n to HDMI: still runs" runs
    route speaker; sleep 2
    check "move $n back: still runs" runs
done
qa_done
