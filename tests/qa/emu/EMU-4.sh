# title: Every test game (tests/qa/fixtures, never in the image) runs in the QA profile; removed at the end with a catalog check
# level: rc
# layer: D
# needs: qa-profile fixtures
# timeout: 1500
# covers: daemon:libraryd:SCAN daemon:libraryd:DELETE
qa_require_idle
# fx_changed SHOT...: some consecutive pair of captures differs in > 10 % of the
# pixels of the screen's centre (notifications and the overlay excluded).
fx_changed() {
    python3 - "${@/#/$QA_RUN/shots/}" <<'PY'
import sys
def load(p):
    d = open(p + '.ppm', 'rb').read().split(b'\n', 3)
    w, h = map(int, d[1].split())
    return w, h, d[3]
shots = [load(p) for p in sys.argv[1:]]
best = 0
for (w, h, a), (_, _, b) in zip(shots, shots[1:]):
    # The centre only: no notifications (top), no performance overlay (bottom).
    idx = [(y * w + x) for y in range(int(h * 0.25), int(h * 0.80), 4) for x in range(int(w * 0.2), int(w * 0.8), 4)]
    idx = [i for i in idx if i * 3 + 3 <= min(len(a), len(b))]
    diff = sum(1 for i in idx if a[i*3:i*3+3] != b[i*3:i*3+3]) / len(idx)
    best = max(best, diff)
print('%.1f%% of the picture changed' % (best * 100))
sys.exit(0 if best > 0.10 else 1)
PY
}
check "performance overlay on in the QA profile (emud measures fps only then)" qa_emu_overlay_on || qa_done
mapfile -t games < <(qa_fixture_games "")
# QA_FIXTURE_SYSTEMS="sys ...": only those systems' games (while working on them).
if [ -n "${QA_FIXTURE_SYSTEMS:-}" ]; then
    mapfile -t games < <(printf '%s\n' "${games[@]}" | awk -F'\t' -v l=" $QA_FIXTURE_SYSTEMS " 'index(l, " " $2 " ")')
fi
check "scan found the test games (${#games[@]})" test "${#games[@]}" -gt 0
for g in "${games[@]}"; do
    IFS=$'\t' read -r id sys path <<<"$g"
    if qa_bios_missing "$sys"; then qa_log "SKIP $sys ${path##*/}: this console has no $sys BIOS (copyrighted: put your own on the test console)"; continue; fi
    qa_require_idle
    remote "nuubos-emuctl launch $id new" >/dev/null
    run=0 fps=0 st=""
    for i in $(seq 1 30); do
        st="$(remote 'nuubos-emuctl status')"
        if [ "$(kv state <<<"$st")" = running ]; then
            fps="$(kv fps <<<"$st")"; [ "${fps%.*}" -gt 0 ] 2>/dev/null && run=$((run+1))
            [ "$run" -ge 4 ] && break
        fi
        sleep 1
    done
    check "$sys ${path##*/} on $(kv core <<<"$st") (fps $fps)" test "$run" -ge 4
    # Self-built ROMs (fixtures/src) change the picture all the time: a
    # still picture means a BIOS/boot screen, not our program.
    # Amiga: without a Kickstart emud runs PUAE on AROS, which does not run
    # our boot block (docs/dev/qa.md "Findings"): checked only with one.
    if [ "$sys" = amiga ] && [ "$(remote 'nuubos-biosctl status' | awk -F'\t' '$1=="system=amiga" {print $5}')" = 0 ]; then
        qa_log "amiga: picture check skipped, no Kickstart on this console (AROS does not run the test boot block)"
    elif [ "$run" -ge 4 ] && [[ "${path##*/}" == qa-* ]]; then
        # PC Engine CD: the System Card waits for RUN (Start) on player 1,
        # pressed on the built-in controller's own evdev node.
        if [ "$sys" = pcecd ]; then remote "/tmp/evdev-press '${QA_PAD_NAME:-gpio-keys-gamepad}' 315" >/dev/null; sleep 2; fi
        ui_shot "fx-$sys-1"; sleep 0.7; ui_shot "fx-$sys-2"; sleep 0.7; ui_shot "fx-$sys-3"
        check "$sys: the test program runs (the picture changes)" fx_changed "fx-$sys-1" "fx-$sys-2" "fx-$sys-3"
    fi
    printf '%s\t%s\t%s\n' "$sys" "$(kv core <<<"$st")" "$fps" >> "$QA_RUN/fixture-fps.tsv"
    remote 'nuubos-emuctl quit' >/dev/null
    for _ in $(seq 1 20); do qa_idle && break; sleep 1; done
done
qa_done
