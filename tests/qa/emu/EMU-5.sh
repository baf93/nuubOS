# title: In-game functions (QA profile): NDS layout/corner, hotkey, RetroArch menus, overlay text, RetroArch reset, games card lost
# level: rc
# layer: D
# needs: qa-profile fixtures qa-sock
# games: nds snes
# timeout: 300
# covers: daemon:emud:NDS_LAYOUT daemon:emud:NDS_CORNER daemon:emud:NDS_AUTOSWAP daemon:emud:HOTKEY daemon:emud:MENU daemon:emud:ADVANCED daemon:emud:OVERLAY_TEXT daemon:emud:RESET_RETROARCH daemon:emud:STORAGE_LOST
qa_needs qa-sock
qa_require_idle
check "performance overlay on in the QA profile" qa_emu_overlay_on || qa_done
st() { remote 'nuubos-emuctl status'; }
w() { for _ in $(seq 1 "$3"); do [ "$(st | kv "$1")" = "$2" ] && return 0; sleep 1; done; return 1; }
launch() { remote "nuubos-emuctl launch $1 new" >/dev/null; w state running 25 && sleep 3; }
quit() { remote 'nuubos-emuctl quit' >/dev/null; w state idle 20; }

# NDS: layouts and corner on melonDS (the test game bunnygarden).
nds="$(qa_fixture_games nds | head -n1 | cut -f1)"
if [ -n "$nds" ] && launch "$nds"; then
    l0="$(st | kv nds_layout)"
    check "NDS_LAYOUT 2" bash -c "[ \"\$(qsock emud 'NDS_LAYOUT\t2')\" = OK ]"
    check "layout is 2" w nds_layout 2 5
    check "NDS_CORNER 1" bash -c "[ \"\$(qsock emud 'NDS_CORNER\t1')\" = OK ]"
    check "corner is 1" w nds_corner 1 5
    # Auto Swap Screens (melonDS patch 0028): live, kept for the game.
    check "NDS_AUTOSWAP 1" bash -c "[ \"\$(qsock emud 'NDS_AUTOSWAP\t1')\" = OK ]"
    check "auto swap is on" w nds_autoswap 1 5
    check "NDS_AUTOSWAP 0" bash -c "[ \"\$(qsock emud 'NDS_AUTOSWAP\t0')\" = OK ]"
    check "auto swap is off" w nds_autoswap 0 5
    check "hotkey screen_layout answers" bash -c "remote 'nuubos-emuctl hotkey screen_layout' | grep -q '^OK'"
    check "layout changed by the hotkey" bash -c "[ \"\$(remote 'nuubos-emuctl status' | sed -n 's/^nds_layout=//p')\" != 2 ]"
    check "overlay text answers" bash -c "qsock emud OVERLAY_TEXT | grep -q ."
    check "RetroArch menu without a game refused during a game" bash -c "remote 'nuubos-emuctl menu' | grep -q '^ERR'"
    check "advanced menu opens" bash -c "remote 'nuubos-emuctl advanced' | grep -q '^OK'"
    sleep 2
    remote 'nuubos-emuctl resume' >/dev/null
    quit
else
    qa_log "no NDS test game running: NDS part skipped"
fi
# A non-NDS game refuses the NDS commands; STORAGE_LOST of another card leaves it running.
sd1="$(qa_fixture_games snes | head -n1 | cut -f1)"
if [ -n "$sd1" ] && launch "$sd1"; then
    check "NDS_LAYOUT refused on another core" bash -c "qsock emud 'NDS_LAYOUT\t1' | grep -q '^ERR core'"
    check "NDS_AUTOSWAP refused on another core" bash -c "qsock emud 'NDS_AUTOSWAP\t1' | grep -q '^ERR core'"
    qsock emud 'STORAGE_LOST\t/media/sd2' >/dev/null
    sleep 2
    check "games card lost: a game from SD1 keeps running" w state running 3
    quit
fi
# A game from SD2 (the console's own, when present) ends cleanly when its card is reported lost.
sd2g="$(remote 'grep -v "^#" /userdata/library/catalog.tsv' | awk -F'\t' '$3 ~ /^sd2:/ && $2=="snes" && $NF==1 {print $1; exit}')"
if [ -n "$sd2g" ] && grep -q ' /media/sd2 ' <<<"$(remote 'cat /proc/mounts')" && launch "$sd2g"; then
    qsock emud 'STORAGE_LOST\t/media/sd2' >/dev/null
    check "games card lost: the SD2 game ends, back to idle" w state idle 20
else
    qa_log "no SD2 game: card-lost end not tested here"
fi
# RetroArch's own menu without a game (Settings > RetroArch), then closed.
qa_require_idle
check "RetroArch menu without a game opens" bash -c "remote 'nuubos-emuctl menu' | grep -q '^OK'"
check "a session runs for it" w state running 15
quit
# RetroArch reset, in the QA profile only.
qa_in_qa_profile && check "reset-retroarch (QA profile)" bash -c "remote 'nuubos-emuctl reset-retroarch' | grep -q '^OK'"
qa_done
