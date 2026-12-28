# title: A PSP game's save on a full card: the old one stays whole, and it is told (QA profile, both PPSSPP)
# level: nightly
# layer: D
# needs: qa-profile fixtures
# games: psp
# timeout: 150
# PPSSPP patches 0015 (standalone) and 0011 (core). SaveProbe saves 64 KB every
# second. A 1 MB memory disk stands on the profile's
# SAVEDATA: nothing on the card is written; Syncthing holds still meanwhile.
qa_require_idle
game="$(remote 'grep "/qa-fixtures/SaveProbe/" /userdata/library/catalog.tsv' | cut -f1 | head -n1)"
[ -n "$game" ] || qa_skip "no SaveProbe (docker needed to build it)"
SD="/userdata/users/$(qa_profile_id)/saves/psp/SAVEDATA"
qa_restore "nuubos-emuctl game-reset $game >/dev/null; umount '$SD' 2>/dev/null; for p in \$(pidof syncthing); do kill -CONT \$p; done; for p in \$(cat /tmp/qa-watch.pid 2>/dev/null); do kill \$p; done; rm -f /tmp/qa-watch /tmp/qa-watch.pid"
remote "for p in \$(pidof syncthing); do kill -STOP \$p; done; mkdir -p '$SD'
    nuubos-notifyctl watch > /tmp/qa-watch 2>&1 < /dev/null & echo \$! > /tmp/qa-watch.pid"
F="$SD/NUUB000010000"
# Size and sum of the save and of its PARAM.SFO (64 KB and the 16 bytes of the encryption).
state() { remote "cd '$F' 2>/dev/null && echo \"\$(wc -c < DATA.BIN) \$(cat DATA.BIN PARAM.SFO | md5sum | cut -c1-32)\"" 2>/dev/null; }
for core in ppsspp_standalone ppsspp_nuubos; do
    remote "umount '$SD' 2>/dev/null; mount -t tmpfs -o size=1M tmpfs '$SD'; : > /tmp/qa-watch; nuubos-emuctl game-set $game psp core $core >/dev/null; nuubos-emuctl launch $game new >/dev/null; for _ in \$(seq 40); do [ -s '$F/DATA.BIN' ] && break; sleep .5; done; sleep 3"
    ran="$(remote 'nuubos-emuctl status' | kv core)"
    a="$(state)"; sleep 3; b="$(state)"
    check "$core: a save every second, whole (ran $ran: $a, $b)" test "$ran" = "$core" -a "${a%% *}" = 65552 -a "${b%% *}" = 65552 -a "$a" != "$b"
    remote "dd if=/dev/zero of='$SD/fill' bs=4k 2>/dev/null; sleep 4"
    c="$(state)"; sleep 3; d="$(state)"
    check "$core: full card: the last save stays, whole ($c)" test "${c%% *}" = 65552 -a "$c" = "$d"
    check "$core: nothing half written is left" bash -c "! remote 'ls $F' | grep -q '\.tmp'"
    check "$core: told once" bash -c "remote 'grep -c game.no_saving /tmp/qa-watch' | grep -qx 1"
    remote 'nuubos-emuctl quit >/dev/null; for _ in $(seq 40); do nuubos-emuctl status | grep -qx state=idle && break; sleep .5; done'
done
qa_done
