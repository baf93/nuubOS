# title: Launch, run and quit one game per smoke system (QA profile)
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
for sys in $QA_EMU_SMOKE; do
    mapfile -t cands < <(remote "nuubos-libraryctl games system:$sys" | sed -n 's/^game=//p' | awk -F'\t' '{print $1"\t"$3}' | head -n 3)
    [ "${#cands[@]}" -gt 0 ] || { qa_log "$sys: no game on this console, skipped"; continue; }
    started=0 fps=0 name=""
    for c in "${cands[@]}"; do
        id="${c%%$'\t'*}"; name="${c#*$'\t'}"
        qa_require_idle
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
    remote 'nuubos-emuctl quit' >/dev/null
    for _ in $(seq 1 20); do qa_idle && break; sleep 1; done
    check "$sys: quit back to idle" qa_idle
    crash="$(remote 'dmesg | tail -n 30' | grep -E 'segfault|Unable to handle|panfrost.*fault')"
    check "$sys: no crash in the kernel log" test -z "$crash"
done
qa_done
