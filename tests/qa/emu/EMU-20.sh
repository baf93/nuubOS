# title: A full card keeps the old save and the old states whole, and says so (QA profile)
# level: nightly
# layer: D
# needs: qa-profile fixtures
# games: gbc
# timeout: 150
# covers: daemon:emud:SAVE_FAILED
# RetroArch patch 0021. uCity (gbc) has a battery save. A 4 MB memory disk
# stands on the profile's gbc folders, so nothing of the profile is touched;
# Syncthing holds still meanwhile, the folders may be shared.
qa_require_idle
game="$(qa_fixture_games gbc | head -n1 | cut -f1)"
[ -n "$game" ] || qa_skip "no gbc test game"
U="/userdata/users/$(qa_profile_id)"
qa_restore "for d in saves states; do umount '$U/'\$d/gbc; done 2>/dev/null; for p in \$(pidof syncthing); do kill -CONT \$p; done; for p in \$(cat /tmp/qa-watch.pid 2>/dev/null); do kill \$p; done; rm -f /tmp/qa-watch /tmp/qa-watch.pid"
remote "for p in \$(pidof syncthing); do kill -STOP \$p; done
    for d in saves states; do mkdir -p '$U/'\$d/gbc && mount -t tmpfs -o size=4M tmpfs '$U/'\$d/gbc || exit 1; done
    nuubos-notifyctl watch > /tmp/qa-watch 2>&1 < /dev/null & echo \$! > /tmp/qa-watch.pid"
check "memory disks in place" bash -c "[ \"\$(remote 'grep -c \"^tmpfs $U/\" /proc/mounts')\" = 2 ]" || true
[ "$QA_FAILED" = 0 ] || qa_done
launch() { remote "nuubos-emuctl launch $game new >/dev/null; for _ in \$(seq 50); do nuubos-emuctl status | grep -qx state=running && break; sleep .5; done; sleep 4"; }
save() { remote 'nuubos-emuctl save; for _ in $(seq 20); do nuubos-emuctl status | grep -qx state_busy=0 && break; sleep .3; done'; }
quit() { remote 'nuubos-emuctl quit >/dev/null; for _ in $(seq 40); do nuubos-emuctl status | grep -qx state=idle && break; sleep .5; done'; }
sums() { remote "cd '$U' && find saves/gbc states/gbc -type f ! -name '*.png' | sort | grep -v /fill | tr '\n' '\0' | xargs -0 md5sum"; }
launch
check "told at the start: less than 32 MB free" bash -c "remote 'grep -c game.no_saving /tmp/qa-watch' | grep -qx 1"
save >/dev/null; save >/dev/null; save >/dev/null
quit
# Half of the battery save: the one at the end differs from it and must be
# written (the same one is not written again: less wear).
remote "cd '$U/saves/gbc' && for f in *.srm; do n=\$(wc -c < \"\$f\"); head -c \$((n/2)) \"\$f\" > h && mv h \"\$f\"; done"
before="$(sums)"
printf '%s\n' "$before" | sed 's/^/  # /'
check "a battery save and four states are there (the last one at the end of the game)" test "$(grep -c 'saves/gbc.*\.srm$' <<<"$before")/$(grep -cE '\.state[0-9]*$' <<<"$before")" = 1/4
check "no temporary file" bash -c "! grep -q '\.tmp' <<<'$before'"
remote "for d in saves states; do dd if=/dev/zero of='$U/'\$d/gbc/fill bs=4k 2>/dev/null; done; : > /tmp/qa-watch"
launch
save >/dev/null; save >/dev/null
sleep 1
notes="$(remote 'tr -d "\000" < /tmp/qa-watch')"
quit
after="$(sums)"
[ "$before" = "$after" ] || diff <(echo "$before") <(echo "$after") | sed 's/^/  # /'
check "full card: the old save and states are whole, nothing else left" test "$before" = "$after"
check "the failed save is told" grep -q "game.state.failed\|game.no_saving" <<<"$notes"
[ "$(grep -c game.no_saving <<<"$notes")" -ge 2 ] || printf '%s\n' "$notes" | sed 's/^/  # /'
check "and that the card is full, by RetroArch too" test "$(grep -c game.no_saving <<<"$notes")" -ge 2
qa_done
