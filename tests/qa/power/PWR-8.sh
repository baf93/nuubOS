# title: A game that needs the full clock all the time has it, and only while it is played
# level: nightly
# layer: D
# needs: qa-profile
# timeout: 90
# covers: system:gba
# schedutil went down to 1032 MHz after every light frame of LEGO Star Wars (GBA):
# 50-55 of 60 fps while moving (user, 2026-12-26). docs/dev/perf-power.md 3.1.
qa_require_idle
qa_in_qa_profile || { qa_bad "not in the QA profile"; qa_done; }
game="$(remote 'nuubos-libraryctl games system:gba' | sed -n 's/^game=//p' | head -n1 | cut -f1)"
[ -n "$game" ] || { qa_skip "no GBA game on this console"; qa_done; }
conf="/userdata/users/$(qa_profile_id)/appdata/nuubos-emulation/games/$game.conf"
qa_restore "nuubos-emuctl status | grep -q '^state=running' && nuubos-emuctl quit; nuubos-emuctl game-reset $game >/dev/null; true"
min() { remote 'cat /sys/devices/system/cpu/cpufreq/policy0/scaling_min_freq'; }
wait_min() { for _ in $(seq 1 "$2"); do [ "$(min)" = "$1" ] && return 0; sleep 1; done; return 1; }
low="$(remote 'cat /sys/devices/system/cpu/cpufreq/policy0/cpuinfo_min_freq')"
check "at Home the clock is free ($(min))" test "$(min)" = "$low"
remote "nuubos-emuctl game-reset $game >/dev/null; mkdir -p ${conf%/*}; echo cpu_step=3 >> $conf"
check "a GBA game starts" test "$(remote "nuubos-emuctl launch $game new")" = OK || qa_done
check "its clock is held at the highest" wait_min 1416000 20
remote 'nuubos-emuctl pause' >/dev/null
check "not while it is paused" wait_min "$low" 5
remote 'nuubos-emuctl resume' >/dev/null
check "again when it goes on" wait_min 1416000 8
remote 'touch /run/nuubos/screen-off; nuubos-power-mode refresh' >/dev/null
check "not with the screen off" test "$(min)" = "$low"
remote 'rm -f /run/nuubos/screen-off; nuubos-power-mode refresh' >/dev/null
remote 'nuubos-emuctl quit' >/dev/null; for _ in $(seq 1 20); do qa_idle && break; sleep 1; done
check "back at Home it is free again" wait_min "$low" 5
qa_done
