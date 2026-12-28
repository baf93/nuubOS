# title: PSP buttons: PPSSPP standalone sees every button of the built-in controller, L and R too (QA profile)
# level: nightly
# layer: D
# needs: qa-profile fixtures evdev-press drm-grab
# games: psp
# timeout: 120
# covers: system:psp
# PPSSPP's SDL pad sends L and R as buttons its own default map does not wait
# for: they did nothing from nightly 4 (user, 2026-12-25). The test game is
# white while the PSP sees any button held (tools/latency/psp-probe).
qa_needs evdev-press
qa_require_idle
qa_in_qa_profile || { qa_bad "not in the QA profile"; qa_done; }
id="$(remote 'grep "/qa-fixtures/PadProbe/" /userdata/library/catalog.tsv' | cut -f1 | head -n1)"
[ -n "$id" ] || qa_skip "the PSP pad probe is not on the console"
dir="/userdata/users/$(qa_profile_id)/appdata/ppsspp_standalone"
# As for a user who comes from nightly 4: PPSSPP's own wrong map, no marker.
remote "[ -f $dir/controls.ini ] && cp $dir/controls.ini /tmp/qa-controls.ini && sed -i 's/^L = .*/L = 1-45,10-194/; s/^R = .*/R = 1-51,10-195/' $dir/controls.ini && rm -f $dir/.nuubos-defaults-4; true"
qa_restore "[ -s /tmp/qa-controls.ini ] && mv /tmp/qa-controls.ini $dir/controls.ini; true"
check "launch" test "$(remote "nuubos-emuctl launch $id new")" = OK || qa_done
for _ in $(seq 1 20); do [ "$(remote 'nuubos-emuctl status' | kv state)" = running ] && break; sleep 1; done
sleep 4
check "PPSSPP standalone runs it" test "$(remote 'nuubos-emuctl status' | kv core)" = ppsspp_standalone
# The middle of the picture: 0 black, 255 white.
middle() { ui_shot "$1"; python3 - "$QA_RUN/shots/$1.ppm" <<'P'
import sys
d = open(sys.argv[1], 'rb').read(); h = d.split(b'\n', 3); w, t = map(int, h[1].split())
print(h[3][(t // 2 * w + w // 2 + 20) * 3])
P
}
check "black with nothing held" test "$(middle psp-none)" -lt 60
# PPSSPP shows the game's black picture a moment before it reads the pad: the
# first button waits for it, all are then judged alike (A was the first, 2026-12-26).
t0=$(date +%s); for _ in 1 2 3 4 5 6; do
    remote "(/tmp/evdev-press gpio-keys-gamepad 314 800 >/dev/null 2>&1 &) ; sleep 0.3"; [ "$(middle psp-first)" -gt 200 ] && break; sleep 1
done
qa_log "the game answers to a button $(( $(date +%s) - t0 )) s after the first press"; sleep 1
for k in A:305 B:304 X:307 Y:308 L:310 R:311 Up:544 Down:545 Left:546 Right:547 Start:315 Select:314; do
    remote "(/tmp/evdev-press gpio-keys-gamepad ${k#*:} 1500 >/dev/null 2>&1 &) ; sleep 0.3"
    m="$(middle "psp-${k%:*}")"; check "${k%:*} reaches the game ($m)" test "$m" -gt 200
    sleep 1
done
remote 'nuubos-emuctl quit' >/dev/null
for _ in $(seq 1 15); do qa_idle && break; sleep 1; done
check "back to idle" qa_idle
qa_done
