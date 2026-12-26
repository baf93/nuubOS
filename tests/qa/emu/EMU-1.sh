# title: Launch, run at full speed and quit one game per smoke system, with the CRT look on (QA profile)
# level: nightly
# layer: D
# needs: qa-profile
# covers: system:snes system:psx system:gba daemon:emud:LAUNCH daemon:emud:QUIT daemon:emud:STATUS
# timeout: 300
qa_require_idle
check "performance overlay on in the QA profile (emud measures fps only then)" qa_emu_overlay_on || qa_done
# A setting left behind makes every speed here meaningless (Preemptive Frames
# left on by EMU-8: Dreamcast 22 fps for 55, 2026-12-25).
left="$(remote "grep -hE '^(preemptive_frames_enable|run_ahead_enabled) = \"true\"' /userdata/users/$(qa_profile_id)/appdata/retroarch/retroarch.cfg")"
check "no run-ahead or preemptive frames left on in the QA profile${left:+: $left}" test -z "$left"
# The heaviest picture a user can choose: with it a light game was held at 30
# fps for good after a slow start (2026-12-25; this test asked for fps > 0).
crt="$(remote 'nuubos-emuctl settings' | kv crt)"
qa_restore "nuubos-emuctl set crt ${crt:-0}"
remote 'nuubos-emuctl set crt 1' >/dev/null
# full FPS: the 50 or 60 pictures a second of these consoles.
full() { awk -v f="$1" 'BEGIN { exit !((f >= 48.8 && f <= 51) || (f >= 58.8 && f <= 61)) }'; }
for sys in $QA_EMU_SMOKE; do
    mapfile -t cands < <(remote "nuubos-libraryctl games system:$sys" | sed -n 's/^game=//p' | awk -F'\t' '{print $1"\t"$3}' | head -n 3)
    [ "${#cands[@]}" -gt 0 ] || { qa_log "$sys: no game on this console, skipped"; continue; }
    started=0 fps=0 name=""
    for c in "${cands[@]}"; do
        id="${c%%$'\t'*}"; name="${c#*$'\t'}"
        qa_require_idle
        # As the first time ever: what a slow launch had taught the console (the
        # full clock) hid a game at 30 fps from every later run (2026-12-26).
        remote "nuubos-emuctl game-reset $id" >/dev/null
        out="$(remote "nuubos-emuctl launch $id new")"
        [ "$out" = OK ] || { qa_log "$sys: $name not launched ($out), next"; continue; }
        for i in $(seq 1 30); do
            st="$(remote 'nuubos-emuctl status')"
            if [ "$(kv state <<<"$st")" = running ]; then
                started=1; fps="$(kv fps <<<"$st")"
                [ "${fps%.*}" -gt 0 ] 2>/dev/null && [ "$i" -ge 12 ] && break
            fi
            sleep 1
        done
        break
    done
    check "$sys: $name runs (fps $fps)" test "$started" = 1 -a "${fps%.*}" -gt 0
    [ "$started" = 1 ] || continue
    # The CPU limit comes 10 seconds after the start: measured with it.
    for _ in $(seq 1 12); do remote '[ -s /run/nuubos/game-cpu-max ]' && break; sleep 1; done
    check "$sys: the CPU limit is on ($(remote 'cat /run/nuubos/game-cpu-max'))" remote '[ -s /run/nuubos/game-cpu-max ]'
    sleep 2
    good=0 seen=""
    for _ in 1 2 3 4 5 6; do
        fps="$(remote 'nuubos-emuctl status' | kv fps)"; seen="$seen $fps"
        full "$fps" && good=$((good + 1))
        sleep 1
    done
    check "$sys: full speed, 5 seconds of 6 at least ($seen )" test "$good" -ge 5
    # It comes and goes (Addams Family Values, 30 for 50 once in twenty starts,
    # 2026-12-26): keep what the compositor measured, it is gone at the reboot.
    [ "$good" -ge 5 ] || { remote 'grep gamewl: "/proc/$(pidof nuubui-home | cut -d" " -f1)/fd/2" | tail -n 25; cat /run/nuubos/emulation/session.cfg; head -20 /proc/loadavg /proc/uptime; cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq /sys/class/devfreq/*/cur_freq' > "$QA_RUN/logs/EMU-1-$sys-slow.txt" 2>&1; qa_log "$sys: slow, details in logs/EMU-1-$sys-slow.txt"; }
    check "$sys: full speed without the full clock" bash -c "! remote 'grep cpu_step=2 /userdata/users/$(qa_profile_id)/appdata/nuubos-emulation/games/$id.conf'"
    remote 'nuubos-emuctl quit' >/dev/null
    for _ in $(seq 1 20); do qa_idle && break; sleep 1; done
    check "$sys: quit back to idle" qa_idle
    crash="$(remote 'dmesg | tail -n 30' | grep -E 'segfault|Unable to handle|panfrost.*fault')"
    check "$sys: no crash in the kernel log" test -z "$crash"
done
qa_done
