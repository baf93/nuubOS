# title: Systems that need a BIOS run a game of this console (QA profile): Amiga, C64, Saturn, Mega-CD
# level: nightly
# layer: D
# needs: qa-profile
# timeout: 300
# covers: system:amiga system:c64 system:saturn system:segacd core:puae_libretro.so core:vice_x64_libretro.so core:yabasanshiro_nuubos_libretro.so
# No BIOS or game of theirs can be in the fixtures. The first game of the
# system must run at a speed and change its picture. A system without a
# BIOS or a game here is named in the log, not passed.
qa_require_idle
check "performance overlay on in the QA profile (emud measures fps only then)" qa_emu_overlay_on || qa_done
ran=0
for sys in amiga c64 saturn segacd; do
    if qa_bios_missing "$sys"; then qa_log "SKIP $sys: no BIOS on this console"; continue; fi
    game="$(remote "nuubos-libraryctl games system:$sys" | sed -n 's/^game=//p' | head -n1 | cut -f1)"
    [ -n "$game" ] || { qa_log "SKIP $sys: no game on this console"; continue; }
    ran=$((ran+1))
    remote "nuubos-emuctl launch $game new" >/dev/null
    st="$(remote 'n=0; for _ in $(seq 40); do s="$(nuubos-emuctl status)"; f="$(echo "$s" | sed -n "s/^fps=//p")"
        echo "$s" | grep -qx state=running && [ "${f%.*}" -gt 0 ] 2>/dev/null && n=$((n+1)); [ $n -ge 4 ] && break; sleep .5; done; echo "$s"; echo n=$n')"
    fps="$(kv fps <<<"$st")"; core="$(kv core <<<"$st")"
    check "$sys: a game runs on $core (fps $fps)" test "$(kv n <<<"$st")" -ge 4
    if [ "$(kv n <<<"$st")" -ge 4 ]; then
        shots=()
        # A boot screen may stand still for some seconds: up to 20 s for a change.
        moved=1
        for i in 1 2 3 4 5 6 7; do
            ui_shot "bios-$sys-$i"; shots+=("bios-$sys-$i")
            [ "$i" -gt 1 ] && fx_changed "${shots[@]}" >/dev/null && { moved=0; break; }
            sleep 2.5
        done
        check "$sys: the picture changes" test "$moved" = 0
    fi
    remote 'nuubos-emuctl quit; for _ in $(seq 40); do nuubos-emuctl status | grep -qx state=idle && break; sleep .5; done' >/dev/null
done
[ "$ran" -gt 0 ] || qa_skip "no BIOS with a game on this console"
qa_done
