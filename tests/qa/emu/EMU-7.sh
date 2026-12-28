# title: PSP GPU readback modes: the test game runs with ppsspp_skip_gpu_readbacks disabled, enabled and texture (QA profile)
# level: rc
# layer: D
# needs: qa-profile fixtures
# games: psp
# timeout: 300
# PR #55 (1.1): "texture" = PPSSPP's Copy to texture, a third value next to
# disabled (full readback) and enabled (skip, the nuubOS default).
qa_require_idle
check "performance overlay on in the QA profile (emud measures fps only then)" qa_emu_overlay_on || qa_done
game="$(qa_fixture_games psp | head -n1 | cut -f1)"
[ -n "$game" ] || qa_skip "no PSP test game"
qa="$(qa_profile_id)"
opts="/userdata/users/$qa/appdata/retroarch/retroarch-core-options.cfg"
# enabled first: the default, and the first launch creates the options file.
for mode in enabled disabled texture; do
    qa_require_idle
    # Before the first launch the profile has no options file yet (= the default).
    remote "[ -d '${opts%/*}' ] || exit 0; touch '$opts'; sed -i '/^ppsspp_skip_gpu_readbacks = /d' '$opts'; echo 'ppsspp_skip_gpu_readbacks = \"$mode\"' >> '$opts'"
    remote "nuubos-emuctl launch $game new" >/dev/null
    run=0 fps=0 st=""
    for _ in $(seq 1 25); do
        st="$(remote 'nuubos-emuctl status')"
        if [ "$(kv state <<<"$st")" = running ]; then
            fps="$(kv fps <<<"$st")"; [ "${fps%.*}" -gt 0 ] 2>/dev/null && run=$((run+1))
            [ "$run" -ge 4 ] && break
        fi
        sleep 1
    done
    check "readback $mode: the PSP test game runs (fps $fps, core $(kv core <<<"$st"))" test "$run" -ge 4
    remote 'nuubos-emuctl quit' >/dev/null
    for _ in $(seq 1 20); do qa_idle && break; sleep 1; done
    check "readback $mode: the option kept its value" remote "grep -qx 'ppsspp_skip_gpu_readbacks = \"$mode\"' '$opts'"
done
qa_done
