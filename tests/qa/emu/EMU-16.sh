# title: The user's own files as they are: a shader preset in /userdata/shaders is a Video Filter, a ScummVM game copied as a plain folder appears, starts and is removed whole
# level: nightly
# layer: D
# needs: qa-profile
# timeout: 300
# covers: system:nes system:scummvm
qa_require_idle
qa_in_qa_profile || { qa_bad "not in the QA profile"; qa_done; }
check "performance overlay on in the QA profile (emud measures fps only then)" qa_emu_overlay_on || qa_done
running() { local i; for i in $(seq 1 30); do [ "$(remote 'nuubos-emuctl status' | kv state)" = running ] && return 0; sleep 0.5; done; return 1; }
quit_idle() { remote 'nuubos-emuctl quit' >/dev/null; for _ in $(seq 1 20); do qa_idle && break; sleep 1; done; }
fps_ok() { local i f; for i in $(seq 1 12); do f="$(remote 'nuubos-emuctl status' | kv fps)"; python3 -c "import sys; sys.exit(0 if ${f:-0} >= $1 else 1)" && return 0; sleep 1; done; return 1; }
args() { remote 'p=$(pidof retroarch | cut -d" " -f1); [ -n "$p" ] && tr "\0" " " < /proc/$p/cmdline'; }
scanned() { remote 'nuubos-libraryctl scan' >/dev/null; sleep 1; for _ in $(seq 1 60); do [ "$(remote 'nuubos-libraryctl status' | kv scanning)" = 0 ] && return 0; sleep 0.5; done; return 1; }
qa_restore 'nuubos-emuctl status | grep -q "^state=running" && nuubos-emuctl quit; true'

# --- Own shader ----------------------------------------------------------
check "/userdata/shaders is there for the user's own" remote '[ -d /userdata/shaders ]'
qa_restore 'rm -rf "/userdata/shaders/QA Own"'
qa_touched "/userdata/shaders/QA Own (a test preset), removed after"
# The console's own LCD Grid copied: a preset known to work, under a name of the user's.
remote 'mkdir -p "/userdata/shaders/QA Own" && cp -r /usr/share/nuubos/emulation/shaders/. "/userdata/shaders/QA Own/" && cd "/userdata/shaders/QA Own" && ls lcd-grid.*'  >/dev/null
game="$(remote 'nuubos-libraryctl games system:nes' | sed -n 's/^game=//p' | head -n1 | cut -f1)"
if [ -n "$game" ]; then
    qa_restore "nuubos-emuctl game-reset $game >/dev/null; true"
    remote "nuubos-emuctl game-reset $game" >/dev/null
    set="$(remote "nuubos-emuctl game-settings $game nes" 2>/dev/null)"
    check "the preset is offered in Game Settings" grep -q '^user_filter=QA Own/lcd-grid' <<<"$set"
    check "chosen" bash -c "remote \"nuubos-emuctl game-set $game nes filter 'user:QA Own/lcd-grid'\" | grep -q '^OK'"
    check "launch" test "$(remote "nuubos-emuctl launch $game new")" = OK
    check "running" running
    check "RetroArch got the user's preset" grep -q -- '--set-shader /userdata/shaders/QA Own/lcd-grid' <<<"$(args)"
    check "full speed" fps_ok 57
    quit_idle
    remote 'rm -rf "/userdata/shaders/QA Own"'
    check "launch with the preset gone" test "$(remote "nuubos-emuctl launch $game new")" = OK
    check "running with the default picture" running
    check "no missing preset asked for" bash -c "! grep -q 'QA Own'" <<<"$(args)"
    quit_idle
    remote "nuubos-emuctl game-reset $game" >/dev/null
else qa_log "no NES game: own shader not tried"; fi

# --- ScummVM folder ------------------------------------------------------
# The game files of one of the console's own ScummVM games, without its .scummvm.
src="$(remote "sed -n '/\tscummvm\t/p' /userdata/library/catalog.tsv" | awk -F'\t' '$NF==1 {print $3; exit}')"
[ -n "$src" ] || { qa_log "no ScummVM game: folder not tried"; qa_done; }
case "$src" in sd2:*) src="/media/sd2/roms/${src#sd2:}" ;; /*) ;; *) src="/userdata/roms/$src" ;; esac
from="${src%/*}"; case "$from" in */scummvm) qa_log "the ScummVM game has no folder of its own: not tried"; qa_done ;; esac
root="${from%/scummvm/*}/scummvm"; dir="$root/QA Plain Folder"
remote 'grep -v "^#" /userdata/library/catalog.tsv' | sort > "$QA_RUN/emu16.before"
qa_restore "rm -rf '$dir'; nuubos-libraryctl scan; sleep 5; for id in \$(grep -F 'QA Plain Folder' /userdata/library/catalog.tsv | cut -f1); do nuubos-libraryctl delete \$id confirm; done; true"
qa_touched "a copy of '$from' as '$dir', removed after"
check "game copied as a plain folder" remote "cp -r '$from' '$dir' && rm -f '$dir'/*.scummvm"
check "scan" scanned
id="$(remote "grep -F 'QA Plain Folder' /userdata/library/catalog.tsv" | cut -f1 | head -n1)"
check "it appears by itself, once" test "$(remote "grep -cF 'QA Plain Folder' /userdata/library/catalog.tsv")" = 1
if [ -n "$id" ]; then
    check "launch" test "$(remote "nuubos-emuctl launch $id new")" = OK
    check "running" running
    sleep 6
    check "still running (the core found the game)" running
    check "the game draws ($(remote 'nuubos-emuctl status' | kv fps) fps)" fps_ok 10
    [[ " $QA_HAVE " == *" drm-grab "* ]] && ui_shot scummvm-folder >/dev/null 2>&1
    quit_idle
    remote "nuubos-libraryctl delete $id confirm" >/dev/null
    check "Delete Game removes the whole folder" remote "[ ! -e '$dir' ]"
fi
check "scan" scanned
remote 'grep -v "^#" /userdata/library/catalog.tsv' | sort > "$QA_RUN/emu16.after"
check "catalog as before" diff -q "$QA_RUN/emu16.before" "$QA_RUN/emu16.after"
qa_done
