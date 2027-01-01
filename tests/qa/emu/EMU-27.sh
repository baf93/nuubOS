# title: A save state names its emulator: shown with its name, left alone by Resume, opens with the emulator that made it; the automatic ones do not overwrite each other (QA profile)
# level: nightly
# layer: D
# needs: qa-profile qa-sock
# covers: daemon:emud:STATES daemon:emud:SAVE_FILES daemon:emud:DELETE_STATE
# timeout: 240
# User, 2027-01-01 (RetroArch patch 0024). All the rules are in the host test
# game-settings.py with made-up files; here real emulators write and read them.
qa_needs qa-sock
qa_require_idle
qa_in_qa_profile || { qa_bad "not in the QA profile"; qa_done; }
# A Game Boy game without states in the QA profile: none of the user's.
game=""
for g in $(remote 'nuubos-libraryctl games system:gb' | sed -n 's/^game=//p' | cut -f1 | head -n 20); do
    remote "nuubos-emuctl states $g" | grep -q '^state=' || { game="$g"; break; }
done
[ -n "$game" ] || qa_skip "no Game Boy game without save states"
own=gambatte other=mgba
qa_restore "nuubos-emuctl game-set $game gb core ''; true"
qa_restore 'nuubos-emuctl status | grep -q "^state=running" && nuubos-emuctl quit; true'
files="$(qsock emud "SAVE_FILES\\t$game")"
base="$(printf '%s' "$files" | cut -f2)"
check "SAVE_FILES says where the states are" bash -c "case '$base' in /userdata/users/*/states/*) ;; *) exit 1;; esac"
qa_restore "rm -f '$base'.state*"
states() { remote "nuubos-emuctl states $game" | sed -n 's/^state=//p'; }
waitst() { for _ in $(seq 1 40); do [ "$(remote 'nuubos-emuctl status' | kv "$1")" = "$2" ] && return 0; sleep 0.5; done; return 1; }
play() { remote "nuubos-emuctl launch $game $1" >/dev/null; waitst state running; sleep 3; }
stop() { remote 'nuubos-emuctl quit' >/dev/null; waitst state idle; }
core() { remote 'nuubos-emuctl status' | kv core; }
save() { remote "nuubos-emuctl slot $1; nuubos-emuctl save" >/dev/null; sleep 1; waitst state_busy 0; }
remote "nuubos-emuctl game-set $game gb core $other" >/dev/null
play new; check "$other runs" test "$(core)" = $other; save 2; stop
sleep 2
remote "nuubos-emuctl game-set $game gb core $own" >/dev/null
check "its state is listed with its name" bash -c "printf '%s\n' '$(states)' | awk -F'\t' '\$1 == 2 && tolower(\$5) == \"mgba\" { f = 1 } END { exit !f }'"
play resume
check "Resume stays with $own" test "$(core)" = $own
check "a state of $own" save 1
stop
list="$(states)"
check "its own state without a name" bash -c "printf '%s\n' '$list' | awk -F'\t' '\$1 == 1 && NF < 5 { f = 1 } END { exit !f }'"
play slot:2
check "the other's state starts $other" test "$(core)" = $other
check "for this session only" test "$(remote "nuubos-emuctl game-settings $game gb" | kv core)" = $own
stop
# The name is in the file, where another RetroArch skips it.
for p in 1:$own 2:$other; do
    check "slot ${p%%:*} says ${p#*:} inside the file" test "$(remote "cat '$base.state${p%%:*}'" | python3 -c '
import sys, zlib
d = sys.stdin.buffer.read()
if d[:6] == b"#RZIPv":
    d = zlib.decompressobj().decompress(d[24:])
print(d[16:16 + int.from_bytes(d[12:16], "little")].decode() if d[:7] == b"RASTATE" and d[8:12] == b"NCOR" else "none")')" = "${p#*:}"
done
qa_done
