# title: Automatic Save off, for one game and for a system: a plain start is from the beginning, quitting leaves the save states as they were (QA profile)
# level: nightly
# layer: D
# needs: qa-profile
# covers: daemon:emud:GAME_SET daemon:emud:SYSTEM_SET
# timeout: 120
# Discord (leak, 2026-12-30); on by default. The rules one by one are in the
# host test game-settings.py: here the real RetroArch and the real files.
qa_require_idle
qa_in_qa_profile || { qa_bad "not in the QA profile"; qa_done; }
game="$(remote 'nuubos-libraryctl games system:nes' | sed -n 's/^game=//p' | head -n1 | cut -f1)"
[ -n "$game" ] || qa_skip "no NES game"
states() { remote "nuubos-emuctl states $game" | grep '^state=' | cut -f1,2; }
key() { remote "sed -n 's/^$1 = \"\(.*\)\"/\1/p' /run/nuubos/emulation/session.cfg | tail -n1"; }
qa_restore "nuubos-emuctl game-set $game nes autosave ''; nuubos-emuctl system-set nes autosave ''; true"
qa_restore 'nuubos-emuctl status | grep -q "^state=running" && nuubos-emuctl quit; true'
check "on by default" bash -c "remote 'nuubos-emuctl game-settings $game nes' | grep -qx 'autosave='"
before="$(states)"
for who in game system; do
    remote "nuubos-emuctl game-set $game nes autosave ''; nuubos-emuctl system-set nes autosave ''" >/dev/null
    if [ $who = game ]; then r="$(remote "nuubos-emuctl game-set $game nes autosave off")"
    else r="$(remote 'nuubos-emuctl system-set nes autosave off')"; fi
    check "$who: off ($r)" test "${r%%[!A-Z]*}" = OK
    check "$who: a plain start" test "$(remote "nuubos-emuctl launch $game resume")" = OK
    for _ in $(seq 1 20); do [ "$(remote 'nuubos-emuctl status' | kv state)" = running ] && break; sleep 0.5; done
    check "$who: from the beginning" bash -c "! remote 'tr \"\\0\" \" \" < /proc/\$(pidof retroarch | cut -d\" \" -f1)/cmdline' | grep -q -- --entryslot"
    check "$who: RetroArch saves and loads nothing by itself" test "$(key savestate_auto_save)$(key savestate_auto_load)" = falsefalse
    sleep 5
    remote 'nuubos-emuctl quit' >/dev/null
    for _ in $(seq 1 40); do qa_idle && break; sleep 0.5; done
    check "$who: quitting left the states as they were" test "$(states)" = "$before"
done
qa_done
