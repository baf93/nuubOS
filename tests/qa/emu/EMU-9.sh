# title: Default picture (nightly 3): handheld systems fill the screen with the sharp-shimmerless filter, LCD Grid loads its preset, both at full speed (QA profile)
# level: nightly
# layer: D
# needs: qa-profile drm-grab
# covers: system:gb system:gba system:nes
# timeout: 360
# Discord (Thiago, TraceFractal, WhatPriceLJN): Scaling's default fits the
# screen (aspect kept) instead of Smart integer, the default filter is
# sharp-shimmerless, "LCD Grid" a Video Filter choice. TV systems on a square
# panel keep patch 0006's picture (integer path): not checked here.
qa_needs drm-grab
qa_require_idle
check "performance overlay on in the QA profile (emud measures fps only then)" qa_emu_overlay_on || qa_done
args() { remote 'p=$(pidof retroarch | cut -d" " -f1); [ -n "$p" ] && tr "\0" " " < /proc/$p/cmdline'; }
sess() { remote "sed -n 's/^$1 = //p' /run/nuubos/emulation/session.cfg | tail -n1"; }
# Average of the fps readings 6-15 s after the start (the first seconds load).
run_fps() {
    local sum=0 n=0 f
    for i in $(seq 1 15); do
        f="$(remote 'nuubos-emuctl status' | kv fps)"
        [ "$i" -gt 5 ] && [ "${f%.*}" -gt 0 ] 2>/dev/null && { sum="$(python3 -c "print($sum + $f)")"; n=$((n+1)); }
        sleep 1
    done
    [ "$n" -gt 0 ] && python3 -c "print(round($sum / $n, 1))" || echo 0
}
quit_idle() { remote 'nuubos-emuctl quit' >/dev/null; for _ in $(seq 1 20); do qa_idle && break; sleep 1; done; }
qa_restore 'nuubos-emuctl status | grep -q "^state=running" && nuubos-emuctl quit; true'
for sys in gb gba nes; do
    game="$(remote "nuubos-libraryctl games system:$sys" | sed -n 's/^game=//p' | head -n1 | cut -f1)"
    [ -n "$game" ] || { qa_log "$sys: no game on this console, skipped"; continue; }
    qa_restore "nuubos-emuctl game-reset $game >/dev/null; true"
    remote "nuubos-emuctl game-reset $game" >/dev/null
    qa_require_idle
    check "$sys: launch with the defaults" test "$(remote "nuubos-emuctl launch $game new")" = OK
    for _ in $(seq 1 20); do [ "$(remote 'nuubos-emuctl status' | kv state)" = running ] && break; sleep 1; done
    fps="$(run_fps)"
    a="$(args)"; integer="$(sess video_scale_integer)"
    screen="$(grep "^$sys|" "$REPO/package/nuubos/nuubos-emulation/src/display.conf" 2>/dev/null | cut -d'|' -f2)"
    if [ "$screen" = crt ]; then
        [ "$sys" = nes ] && check "nes: the 8 pixel side borders are cropped" remote "grep -qx 'fceumm_overscan_h_left = \"8\"' /userdata/users/$(qa_profile_id)/appdata/retroarch/retroarch-core-options.cfg"
        qa_log "$sys: TV system (integer path on square panels, CRT look when on): picture keys not checked"
    else
        check "$sys: fills the screen (video_scale_integer $integer)" test "$integer" = '"false"'
        check "$sys: sharp-shimmerless preset" grep -q -- '--set-shader /usr/share/nuubos/emulation/shaders/global.slangp\|--set-shader /userdata' <<<"$a"
    fi
    ui_shot "$sys-default" >/dev/null 2>&1
    check "$sys: full speed with the default picture (fps $fps)" python3 -c "import sys; sys.exit(0 if $fps >= 57 else 1)"
    quit_idle
    remote "nuubos-emuctl game-set $game $sys filter grid" >/dev/null
    check "$sys: LCD Grid launch" test "$(remote "nuubos-emuctl launch $game new")" = OK
    for _ in $(seq 1 20); do [ "$(remote 'nuubos-emuctl status' | kv state)" = running ] && break; sleep 1; done
    fps="$(run_fps)"
    check "$sys: LCD Grid preset" grep -q -- '--set-shader /usr/share/nuubos/emulation/shaders/lcd-grid.slangp' <<<"$(args)"
    ui_shot "$sys-grid" >/dev/null 2>&1
    check "$sys: full speed with LCD Grid (fps $fps)" python3 -c "import sys; sys.exit(0 if $fps >= 57 else 1)"
    quit_idle
    remote "nuubos-emuctl game-reset $game" >/dev/null
    check "$sys: back to idle" qa_idle
done
qa_done
