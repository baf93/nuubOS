# title: Fast-forward keeps its speed for as long as it is on, with Vulkan and with OpenGL (QA profile)
# level: nightly
# layer: D
# needs: qa-profile
# timeout: 150
# covers: daemon:emud:FAST_FORWARD
# Two reports (nightly 4, nightly 5): the swap chain had too few images, each
# frame waited for the screen, and the speed was back to normal after a second
# or never went up. The emulator's own CPU time tells them apart: it runs at
# most three times the frames, so it must stay well above the normal one from
# the third second on (measured: 23 against 52-59 with Vulkan; 23 with the bug).
qa_require_idle
game="$(remote 'nuubos-libraryctl games system:nes' | sed -n 's/^game=//p' | head -n1 | cut -f1)"
[ -n "$game" ] || qa_skip "no NES game on this console"
qa_restore "nuubos-emuctl quit; nuubos-emuctl game-set $game nes video ''; true" >/dev/null
for driver in vulkan gl; do
    remote "nuubos-emuctl game-set $game nes video $driver" >/dev/null
    remote "nuubos-emuctl launch $game new" >/dev/null
    out="$(remote '
        for _ in $(seq 50); do nuubos-emuctl status | grep -qx state=running && break; sleep .5; done
        cpu() { awk "{print \$14+\$15}" /proc/$(pidof retroarch)/stat; }
        sleep 5; a=$(cpu); sleep 3; b=$(cpu); echo normal=$((b-a))
        nuubos-emuctl fast-forward >/dev/null; sleep 3
        a=$(cpu); sleep 3; b=$(cpu); echo fast=$((b-a))
        nuubos-emuctl fast-forward >/dev/null; sleep 1
        a=$(cpu); sleep 3; b=$(cpu); echo after=$((b-a))
        nuubos-emuctl quit >/dev/null
        for _ in $(seq 40); do nuubos-emuctl status | grep -qx state=idle && break; sleep .5; done')"
    n="$(printf '%s\n' "$out" | kv normal)"; f="$(printf '%s\n' "$out" | kv fast)"; a="$(printf '%s\n' "$out" | kv after)"
    qa_log "$driver: CPU ticks in 3 s: normal $n, fast-forward $f, after $a"
    check "$driver: fast-forward is still fast after 3 seconds" test "${f:-0}" -gt $(( ${n:-9999} * 3 / 2 ))
    check "$driver: back to normal when it is off" test "${a:-9999}" -lt $(( ${n:-0} * 3 / 2 ))
done
remote "nuubos-emuctl game-set $game nes video ''" >/dev/null
qa_done
