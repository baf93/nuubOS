# title: Multi-disc game (QA profile): both discs listed, DISC changes disc through the tray, the game keeps running, bad index refused
# level: rc
# layer: D
# needs: qa-profile fixtures
# games: psx
# timeout: 180
# covers: daemon:emud:DISC
qa_require_idle
check "performance overlay on in the QA profile (emud measures fps only then)" qa_emu_overlay_on || qa_done
st() { remote 'nuubos-emuctl status'; }
w() { for _ in $(seq 1 "$3"); do [ "$(st | kv "$1")" = "$2" ] && return 0; sleep 1; done; return 1; }
fps_ok() { for _ in $(seq 1 10); do f="$(st | kv fps)"; [ "${f%.*}" -gt 0 ] 2>/dev/null && return 0; sleep 1; done; return 1; }
# fixtures/roms.tsv: the PS1 240p suite listed twice in one playlist.
id="$(qa_fixture_games psx | awk -F'\t' '$3 ~ /QA Two Discs\.m3u$/ {print $1; exit}')"
check "two-disc test game in the library (one entry, the playlist)" test -n "$id"
[ -n "$id" ] || qa_done
remote "nuubos-emuctl launch $id new" >/dev/null
check "running" w state running 25
check "game runs (fps > 0)" fps_ok
# The Quick Menu pauses the game: emud then asks RetroArch for the discs.
remote 'nuubos-emuctl pause' >/dev/null
check "two discs reported" w discs 2 10
# The disc of the last time is remembered (RetroArch's .ldci): a run before
# this one leaves the second (2026-12-26).
from="$(st | kv disc)"; to=$((1 - ${from:-0}))
check "on one of the two discs (index ${from:-none})" test "${from:-9}" -le 1
check "an index past the last disc is refused" bash -c "remote 'nuubos-emuctl disc 2' | grep -q '^ERR disc'"
check "DISC $to accepted" bash -c "remote 'nuubos-emuctl disc $to' | grep -q '^OK'"
check "the other disc shown while the tray is open" w disc $to 3
# The change completes once the game runs with the tray open.
remote 'nuubos-emuctl resume' >/dev/null
sleep 4
remote 'nuubos-emuctl pause' >/dev/null
check "still on the other disc after the tray closed" w disc $to 5
remote 'nuubos-emuctl resume' >/dev/null
check "game still running on the other disc (fps > 0)" fps_ok
remote 'nuubos-emuctl quit' >/dev/null
check "quit, back to idle" w state idle 20
qa_done
