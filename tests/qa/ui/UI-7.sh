# title: Start Game page: A held opens it, North arms a save, a second North deletes it, any other key disarms; Details buttons; running-game delete
# level: nightly
# layer: D
# timeout: 240
# needs: qa-profile uinput-nav drm-grab
# covers: daemon:emud:DELETE_STATE
# Discord 2026-12-14 (nightly 3): delete save states with X (North) in the
# state lists. A QA-profile game gets two states (slot 3 + the quit save),
# goes first in Recently Played; A held opens its Start Game sheet.
qa_needs uinput-nav drm-grab
qa_require_idle
qa_in_qa_profile || { qa_bad "not in the QA profile"; qa_done; }
sys="${QA_EMU_SMOKE%% *}"
game="$(remote "nuubos-libraryctl games system:$sys" | sed -n 's/^game=//p' | head -n1 | cut -f1)"
[ -n "$game" ] || { qa_skip "no $sys game on this console"; qa_done; }
st() { remote 'nuubos-emuctl status'; }
waitkv() { for _ in $(seq 1 "$3"); do [ "$(st | kv "$1")" = "$2" ] && return 0; sleep 1; done; return 1; }
nstates() { remote "nuubos-emuctl states $game" | grep -c '^state='; }
qa_restore 'nuubos-emuctl status | grep -q "^state=running" && nuubos-emuctl quit; true'
remote "nuubos-emuctl launch $game new" >/dev/null
check "game running" waitkv state running 25
sleep 3
remote 'nuubos-emuctl slot 3' >/dev/null; waitkv slot 3 5
remote 'nuubos-emuctl save' >/dev/null; sleep 2
remote 'nuubos-emuctl quit' >/dev/null
check "back to idle" waitkv state idle 20
n0="$(nstates)"
check "the game has states ($n0)" test "$n0" -ge 1
for _ in $(seq 1 15); do [ "$(ui_ctx)" = home ] && break; sleep 1; done
home0="$(ui_pid)"
# Left x3 must reach the first card: with Wrap Around Rows on (the default)
# it goes round when Recently Played holds 2 games (the QA run's EMU-1 game).
wrap0="$(remote 'nuubos-libraryctl status' | kv wrap_rows)"
remote 'nuubos-libraryctl wrap-rows 0' >/dev/null
qa_restore "nuubos-libraryctl wrap-rows ${wrap0:-1} >/dev/null; true"
sleep 1
ui_pad_start
qa_restore 'pkill -f "uinput-nav [@]"; pkill -f "sleep 10000[0]"; rm -f /tmp/qa-nav; true'
ui_press UUULLL 200
ui_shot s0
ui_press H
for _ in $(seq 1 10); do [ "$(ui_ctx)" = start-game ] && break; sleep 0.5; done
check "A held opens the Start Game page (ui-context start-game)" test "$(ui_ctx)" = start-game
r="$(ui_shot_until s1 5 ui_shot_check s1 s0)"; check "the page is drawn: $r" test $? = 0
ui_press N
ui_shot s2; n="$(ui_shot_pixels s2 s1)"
check "North arms the latest save (Press again to delete, $n pixels change)" test "$n" -gt 50
ui_press R
check "another key disarms: nothing deleted" test "$(nstates)" = "$n0"
ui_press L
ui_press NN 300
for _ in $(seq 1 10); do [ "$(nstates)" -lt "$n0" ] && break; sleep 0.5; done
n1="$(nstates)"
check "the second North deletes it ($n0 -> $n1)" test "$n1" = "$((n0 - 1))"
ui_shot s3; r="$(ui_shot_check s3)"; check "the page stays open with the list read again: $r" test $? = 0
check "still on the page" test "$(ui_ctx)" = start-game
ui_press B
for _ in $(seq 1 10); do [ "$(ui_ctx)" = home ] && break; sleep 1; done
ui_pad_stop
check "idle (nothing started)" qa_idle
check "back on Home" test "$(ui_ctx)" = home
# Game Details: Play, Start from the Beginning, Save States; Save States
# opens the page, Back goes to Details again.
ui_pad_start
ui_press N
for _ in $(seq 1 10); do [ "$(ui_ctx)" = settings ] && break; sleep 0.5; done
sleep 1; ui_shot d0
ui_press RRRRRRRRRR 200
ui_shot d1
ui_press A
r="$(ui_shot_until d2 4 ui_shot_check d2 d1)"; check "the last button (Options) opens its menu: $r" test $? = 0
ui_press B
ui_press LLLLLLLLLL 150
ui_press RR 300
# The swap Details -> page shows no Home in between (user 2026-12-17):
# frames grabbed right after the press, none close to Home's (s0).
remote "echo 'A 250' > /tmp/qa-nav" </dev/null
home_frames=0
for f in 1 2 3 4; do
    ui_shot "t$f"; d="$(python3 - "$QA_RUN/shots/t$f.ppm" "$QA_RUN/shots/s0.ppm" <<'PY'
import sys
a, b = (open(p, 'rb').read().split(b'\n', 3) for p in sys.argv[1:3])
pa, pb = a[3], b[3]
step = max(1, len(pa) // 3 // 20000)
n = range(0, min(len(pa), len(pb)) // 3, step)
print(int(100 * sum(1 for i in n if pa[i*3:i*3+3] != pb[i*3:i*3+3]) / len(n)))
PY
)"
    [ "$d" -lt 35 ] && home_frames=$((home_frames + 1))
    qa_log "frame $f after Save States: ${d}% differs from Home"
done
check "no Home frame between Game Details and the page ($home_frames)" test "$home_frames" = 0
check "Game Details: Save States opens the page" test "$(ui_ctx)" = start-game
ui_shot s5
ui_press B
for _ in $(seq 1 10); do [ "$(ui_ctx)" = settings ] && break; sleep 0.5; done
check "Back from the page goes to Game Details again" test "$(ui_ctx)" = settings
ui_press B
for _ in $(seq 1 10); do [ "$(ui_ctx)" = home ] && break; sleep 1; done
ui_pad_stop
check "Home again" test "$(ui_ctx)" = home
check "Home process unchanged ($home0)" test "$(ui_pid)" = "$home0"
# The running-game path (the Quick Menu's State Slot list): emud directly.
remote "nuubos-emuctl launch $game new" >/dev/null
if waitkv state running 25; then
    sleep 2
    remote 'nuubos-emuctl slot 5' >/dev/null; waitkv slot 5 5
    remote 'nuubos-emuctl save' >/dev/null; sleep 2
    check "running game: delete-state 5" bash -c "remote 'nuubos-emuctl delete-state 5' | grep -q '^OK'"
    check "running game: slot 5 gone" bash -c "! remote 'nuubos-emuctl states' | grep -q '^state=5	'"
    remote 'nuubos-emuctl quit' >/dev/null
    check "quit back to idle" waitkv state idle 20
else
    qa_bad "the game did not start again"
fi
qa_done
