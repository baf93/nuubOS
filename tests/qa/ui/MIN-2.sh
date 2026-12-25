# title: Minimal stack in a game: memory given back, the game straight on the display, menu over it, Home back at once
# level: nightly
# layer: D
# needs: qa-profile uinput-nav qa-sock
# changes: qa-profile
# timeout: 180
ui_direct || qa_skip "the UI runs on labwc (nuubos-ui-direct on, then restart)"
qa_needs uinput-nav qa-sock
qa_require_idle
check "performance overlay on in the QA profile (emud measures fps only then)" qa_emu_overlay_on || qa_done
for sys in gba snes nes gb; do
    id="$(remote "nuubos-libraryctl games system:$sys" | sed -n 's/^game=//p' | head -n1 | cut -f1)"; [ -n "$id" ] && break
done
[ -n "$id" ] || qa_skip "no 60 fps game on this console"
pid="$(ui_pid)"
own() { remote "awk '/^(Anonymous|Swap):/{s+=\$2} END{print int(s/1024)}' /proc/$pid/smaps_rollup"; }
home="$(own)"
check "$sys: launched" test "$(remote "nuubos-emuctl launch $id new")" = OK || qa_done
for _ in $(seq 1 30); do [ "$(remote 'nuubos-emuctl status' | kv state)" = running ] && break; sleep 1; done
sleep 8
game="$(own)"
check "own memory in the game: $game MB, $home at Home (at most ${QA_DIRECT_GAME_MB:-21})" test "$game" -le "${QA_DIRECT_GAME_MB:-21}"
fps() { remote 'nuubos-emuctl status' | kv fps; }
# The middle of five seconds: one heavy scene of a game's intro (every 3 s in
# one GBA game, 56.5, on every run) is the game's, not the console's.
f="$(for _ in 1 2 3 4 5; do fps; sleep 1; done | sort -n | sed -n 3p)"
check "the game runs at $f fps, middle of 5 seconds (57 or more)" test "${f%.*}" -ge 57
ui_pad_start
qa_restore 'pkill -f "uinput-nav [@]"; pkill -f "sleep 10000[0]"; rm -f /tmp/qa-nav; true'
ui_shot min_game; ui_press M; ui_shot min_over
r="$(ui_shot_check min_over min_game)"; check "the menu over the game: $r" test $? = 0
ui_press M; sleep 4
f="$(fps)"; check "$f fps again after the menu (57 or more)" test "${f%.*}" -ge 57
ui_pad_stop
t0="$(date +%s%N)"; remote 'nuubos-emuctl quit' >/dev/null
for _ in $(seq 1 40); do qa_idle && [ "$(ui_ctx)" = home ] && break; sleep 0.25; done
check "Home is back ($(( ($(date +%s%N) - t0) / 1000000 )) ms)" test "$(ui_ctx)" = home
sleep 4; ui_shot min_after
r="$(ui_shot_check min_after)"; check "Home is drawn whole: $r" test $? = 0
back="$(own)"; check "memory at Home again: $back MB, $home before" test "$back" -le $((home + 6))
check "nuubUI never restarted" test "$(ui_pid)" = "$pid"
qa_done
