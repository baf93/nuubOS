# title: Screen casting of a running game: picture, sound and pace at a (fake) DLNA receiver on this PC
# level: nightly
# layer: D
# needs: qa-profile
# timeout: 90
# covers: daemon:castd:START
# The receiver is package/nuubos/nuubos-cast/tests/cast.py, reached through an
# SSH tunnel; it fetches the console's stream over the network. 2026-12-26,
# minimal stack: 16 pictures a second of a 60 fps game, now 25 (labwc: 19).
command -v ffmpeg >/dev/null || qa_skip "no ffmpeg on this PC"
qa_require_idle
qa_in_qa_profile || { qa_bad "not in the QA profile"; qa_done; }
game="$(remote 'nuubos-libraryctl games system:snes; nuubos-libraryctl games system:nes' | sed -n 's/^game=//p' | head -n1 | cut -f1)"
[ -n "$game" ] || qa_skip "no SNES or NES game"
port=$((20000 + RANDOM % 20000))
mkdir -p "$QA_RUN/cast"
qa_restore 'pkill -f "[n]uubos-cast-session dlna http://127.0.0.1:"; kill -9 $(pidof retroarch) 2>/dev/null; rm -f /tmp/qa-cast.log /tmp/qa-cast.in; true'
DLNA_PORT=$port ADVERTISE_HOST=127.0.0.1 CONSOLE_IP="$(qa_host)" TMPDIR="$QA_RUN/cast" \
    python3 -u "$REPO/package/nuubos/nuubos-cast/tests/cast.py" serve-dlna >"$QA_RUN/cast/rx.log" 2>&1 </dev/null & rx=$!
trap 'kill $rx 2>/dev/null' EXIT
check "launch" test "$(remote "nuubos-emuctl launch $game new")" = OK
sleep 5
# -S none: a connection of its own, the shared one has no tunnel.
${NUUBOS_QA_SSH:-ssh} -S none -R "$port:127.0.0.1:$port" "$QA_TARGET" "export XDG_RUNTIME_DIR=/run/nuubos/wayland-runtime WAYLAND_DISPLAY=/run/nuubos/wayland-runtime/wayland-0 PIPEWIRE_RUNTIME_DIR=/run/nuubos/pipewire
    rm -f /tmp/qa-cast.in; mkfifo /tmp/qa-cast.in; sleep 20 >/tmp/qa-cast.in & # quiet, as castd: /dev/zero keeps a core busy
    /usr/lib/nuubos/nuubos-cast-session dlna http://127.0.0.1:$port/desc.xml QA --audio >/tmp/qa-cast.log 2>&1 </tmp/qa-cast.in & c=\$!; sleep 16; kill \$c; sleep 1" </dev/null
log="$(remote 'cat /tmp/qa-cast.log')"
check "the receiver took the stream" grep -qx '@state casting' <<<"$log"
fps="$(sed -n 's/.*pipeline: \([0-9]*\)\..*/\1/p' <<<"$log" | head -n1)"
qa_log "$(grep -m1 pipeline: <<<"$log")"
# With a TV attached the picture is 1280x720, 1.8 times the panel's: 22 a
# second (13 when the copy waited for the encoder, minimal-stack.md).
min=20; remote '[ "$(cat /sys/class/drm/card0-HDMI-A-1/enabled 2>/dev/null)" = enabled ]' && min=18
check "at least $min pictures a second (${fps:-none})" test "${fps:-0}" -ge $min
check "the game still runs" test "$(remote 'nuubos-emuctl status' | kv state)" = running
remote 'kill -9 $(pidof retroarch)'
kill $rx 2>/dev/null
ts="$(find "$QA_RUN/cast" -name serve-dlna.ts | head -n1)"
info="$(ffmpeg -hide_banner -i "$ts" -af volumedetect -f null - 2>&1 </dev/null)"
check "its picture is the screen's size" grep -q 'Video: mpeg2video.*, [0-9]*x[0-9]*' <<<"$info"
vol="$(sed -n 's/.*mean_volume: -\([0-9]*\).*/\1/p' <<<"$info")"
check "the game is heard there (-${vol:-?} dB)" test "${vol:-91}" -lt 70
moved="$(ffmpeg -v error -ss 4 -i "$ts" -t 6 -an -vf fps=2 -f framemd5 - 2>/dev/null </dev/null | grep -v '^#' | awk '{print $NF}' | sort -u | wc -l)"
check "and it moves ($moved different pictures of 12)" test "$moved" -ge 4
qa_done
