# title: PSP sound and 30 fps: heard at every start, after a crash too; every picture stays two refreshes (QA profile)
# level: nightly
# layer: D
# needs: qa-profile fixtures latency-probe
# games: psp
# timeout: 240
# covers: system:psp
# Two bugs made PSP games silent (user, 2026-12-25): SDL3 restarted the sound
# with nothing to play and never got out of it (one start in three), and
# PPSSPP mutes itself when a copy that crashed is still on its count. And a
# game of 30 pictures a second showed them for one, two or three refreshes.
# On Bluetooth PipeWire takes 1024 frames a cycle and SDL3 had 512 ready:
# 43 holes a second, half of the sound missing (user, 2026-12-27). The test
# makes the speaker's graph take as many.
# The test game (tools/latency/psp-beat) draws every second refresh and hums.
qa_needs latency-probe
qa_require_idle
qa_in_qa_profile || { qa_bad "not in the QA profile"; qa_done; }
id="$(remote 'grep "/qa-fixtures/BeatProbe/" /userdata/library/catalog.tsv' | cut -f1 | head -n1)"
[ -n "$id" ] || qa_skip "the PSP beat probe is not on the console"
until_state() { for _ in $(seq 1 20); do [ "$(remote 'nuubos-emuctl status' | kv state)" = "$1" ] && return 0; sleep 1; done; return 1; }
# The loudest of a second of what the console plays.
loudest() {
    remote "export XDG_RUNTIME_DIR=/run/nuubos/pipewire PIPEWIRE_RUNTIME_DIR=/run/nuubos/pipewire
        (PIPEWIRE_PROPS='{ stream.capture.sink = true }' arecord -q -f S16_LE -r 48000 -c 2 -d 1 /tmp/qa-psp.wav 2>/dev/null) & sleep 2; kill \$! 2>/dev/null
        tail -c +45 /tmp/qa-psp.wav | od -An -v -td2 -w4 | awk '{ a = \$1 < 0 ? -\$1 : \$1; if (a > m) m = a } END { print m + 0 }'; rm -f /tmp/qa-psp.wav"
}
# Holes in three seconds of sound: silence of 64 frames or more between two sounds.
holes() {
    remote "export XDG_RUNTIME_DIR=/run/nuubos/pipewire PIPEWIRE_RUNTIME_DIR=/run/nuubos/pipewire
        (PIPEWIRE_PROPS='{ stream.capture.sink = true }' arecord -q -f S16_LE -r 48000 -c 2 -d 3 /tmp/qa-psp.wav 2>/dev/null) & sleep 4; kill \$! 2>/dev/null
        tail -c +45 /tmp/qa-psp.wav | od -An -v -td2 -w4 | awk '\$1 == 0 && \$2 == 0 { z++; next } { if (z >= 64 && heard) n++; z = 0; heard++ } END { print (heard > 40000 ? n + 0 : \"silent\") }'; rm -f /tmp/qa-psp.wav"
}
quantum() { remote "XDG_RUNTIME_DIR=/run/nuubos/pipewire pw-metadata -n settings 0 clock.force-quantum $1" >/dev/null; }
for i in 1 2 3 4 5 6; do
    check "launch $i" test "$(remote "nuubos-emuctl launch $id new")" = OK || break
    until_state running; sleep 4
    m="$(loudest)"; check "sound at start $i ($m)" test "${m:-0}" -gt 200
    if [ "$i" = 1 ]; then
        check "PPSSPP standalone runs it" test "$(remote 'nuubos-emuctl status' | kv core)" = ppsspp_standalone
        p="$(remote '/tmp/latency-probe pacing 8' | grep '^PACING')"; qa_log "$p"
        two="$(tr ' ' '\n' <<<"$p" | kv stay2)"; new="$(tr ' ' '\n' <<<"$p" | kv new)"
        check "30 pictures a second (${new:-0} in 8 s)" test "${new:-0}" -ge 232
        check "nearly all stay two refreshes (${two:-0} of ${new:-0})" test "$((${two:-0} * 100))" -ge "$((${new:-1} * 95))"
    fi
    if [ "$i" = 2 ]; then
        n="$(holes)"; check "no holes in the sound ($n in 3 s)" test "$n" = 0
        qa_restore 'XDG_RUNTIME_DIR=/run/nuubos/pipewire pw-metadata -n settings 0 clock.force-quantum 0 >/dev/null'
        quantum 1024; sleep 2
        n="$(holes)"; check "none with the cycles of Bluetooth ($n in 3 s)" test "$n" = 0
        quantum 0
    fi
    # The third "crashes": the next ones must be heard all the same.
    if [ "$i" = 3 ]; then remote 'kill -9 $(pidof PPSSPPSDL)'; else remote 'nuubos-emuctl quit' >/dev/null; fi
    until_state idle || break
    sleep 1
done
check "back to idle" qa_idle
qa_done
