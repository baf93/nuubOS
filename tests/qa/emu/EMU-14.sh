# title: Dreamcast: a scene drawn from a texture the game keeps writing goes on moving (replay of Tokyo Xtreme Racer 2, QA profile)
# level: nightly
# layer: D
# needs: qa-profile latency-probe
# timeout: 180
# covers: system:dreamcast
# User, 2026-12-26: "the car went back and forth": the picture stood still, the
# same two shown in turn for ever, with 60 fps on every counter. The core's
# render counter stood still in threaded rendering, and by it the texture
# cache looks again at textures written often (Flycast patch 0004).
qa_needs latency-probe
qa_require_idle
qa_in_qa_profile || { qa_bad "not in the QA profile"; qa_done; }
id="$(remote 'grep -i "tokyo xtreme racer 2" /userdata/library/catalog.tsv' | awk -F'\t' '$2 == "dreamcast" { print $1; exit }')"
[ -n "$id" ] || qa_skip "Tokyo Xtreme Racer 2 is not on the console"
check "launch" test "$(remote "nuubos-emuctl launch $id new")" = OK
# Its replay starts about 50 s after the launch, by itself.
sleep 58
for i in 1 2 3; do
    o="$(remote '/tmp/latency-probe order 2' | grep '^ORDER')"; qa_log "$o"
    n="$(tr ' ' '\n' <<<"$o" | kv distinct)"
    check "the replay moves (${n:-0} different pictures in 2 s)" test "${n:-0}" -ge 40
    sleep 3
done
check "still running" test "$(remote 'nuubos-emuctl status' | kv state)" = running
remote 'kill -9 $(pidof retroarch flycast)' >/dev/null 2>&1   # no save into the user's states
for _ in $(seq 1 15); do qa_idle && break; sleep 1; done
check "back to idle" qa_idle
qa_done
