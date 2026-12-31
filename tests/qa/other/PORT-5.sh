# title: Ports on desktop OpenGL draw at full speed in 64 and 32 bit without a GPU fault; a port with thousands of files answers before Home gives up
# level: nightly
# layer: D
# timeout: 180
# Reddit, 2026-12-29 (Shovel Knight: "The game could not be started"): portsd
# read half a megabyte of every file of a port before it answered (12 s, Home
# waited 8), and the GL shim drew from an unbound block (JOB_BUS_FAULT, 4 fps):
# docs/dev/gl-shim.md. Program: tests/qa/device/qa-gl.c.
qa_require_idle
for f in qa-gl qa-gl32; do [ -x "$REPO/.cache/nuubos/$f" ] || qa_skip "no $f (run tests/qa/device/build.sh)"; done
st="$(remote 'nuubos-portsctl status' </dev/null)"
[ "$(kv portmaster <<<"$st")" = installed ] || qa_skip "PortMaster is not installed"
root="$(remote 'nuubos-libraryctl status' </dev/null | kv ports_root)"; root="${root:-/userdata/roms/ports}"
w() { for _ in $(seq 1 "$3"); do [ "$(remote 'nuubos-portsctl status' </dev/null | kv "$1")" = "$2" ] && return 0; sleep 1; done; return 1; }
qa_restore "nuubos-portsctl status | grep -qx state=idle || nuubos-portsctl quit; sleep 1; rm -rf '$root/QA Port GL.sh' '$root/qa-gl'; for id in \$(grep -F 'QA Port GL.sh' /userdata/library/catalog.tsv | cut -f1); do nuubos-libraryctl delete \$id confirm; done; true"
qa_touched "test port 'QA Port GL.sh' in $root, removed after"
remote "mkdir -p '$root/qa-gl' && cat > '$root/qa-gl/qa-gl'" < "$REPO/.cache/nuubos/qa-gl"
remote "cat > '$root/qa-gl/qa-gl32'" < "$REPO/.cache/nuubos/qa-gl32"
remote "cat > '$root/QA Port GL.sh' && chmod +x '$root/QA Port GL.sh' '$root/qa-gl/'*" <<'PORT'
#!/bin/bash
# nuubOS QA test port (PORT-5).
GAMEDIR="/$directory/ports/qa-gl"
cd /roms/ports/qa-gl
export NUUBOS_SHIM_DESKTOP_GL=1 SDL_VIDEODRIVER=wayland
{ for p in ./qa-gl ./qa-gl32; do [ -e /lib/ld-linux-armhf.so.3 ] || [ $p = ./qa-gl ] || continue; $p s; $p t; $p i; done; echo end=1; } > result 2>&1
PORT
faults() { remote 'dmesg | grep -cE "panfrost.*(js fault|sched timeout)"' </dev/null; }
f0="$(faults)"
out="$(remote "nuubos-portsctl launch 'QA Port GL.sh'" </dev/null)"; check "launch ($out)" grep -q '^OK' <<<"$out"
check "the port ends by itself" w state idle 50
res="$(remote "cat '$root/qa-gl/result'" </dev/null)"; qa_log "$(tr '\n' ' ' <<<"$res")"
modes="s64 t64 i64"; [ "$(kv armhf <<<"$st")" = installed ] && modes="$modes s32 i32" # t32: with the next 32-bit runtime
for m in $modes; do
    l="$(grep "^$m=" <<<"$res")"; n="$(sed -n 's/.*fps=\([0-9]*\).*/\1/p' <<<"$l")"
    case $m in s*) what="shaders linked before the first draw";; t*) what="a shader's own name 'texture'";; *) what="glBegin with every state at its default";; esac
    check "${m#?} bit, $what: drawn (${l:-no answer})" grep -q '=yellow ' <<<"$l"
    check "${m#?} bit, $what: full speed (${n:-0} fps)" test "${n:-0}" -ge 50
done
f1="$(faults)"; check "no GPU fault ($((f1 - f0)))" test "$f1" = "$f0"
# PortMaster's own folder is the big one here (over 2000 files): nothing is written.
remote "printf '#!/bin/bash\nGAMEDIR=\"/\$directory/ports/PortMaster\"\nexit 0\n' > '$root/QA Port GL.sh'" </dev/null
n="$(remote "find '$root/PortMaster' -maxdepth 4 -type f | wc -l" </dev/null)"
r="$(remote "sync; echo 3 > /proc/sys/vm/drop_caches; a=\$(cut -d. -f1 /proc/uptime); nuubos-portsctl launch 'QA Port GL.sh'; echo took=\$((\$(cut -d. -f1 /proc/uptime) - a))" </dev/null)"
t="$(kv took <<<"$r")"; check "a port folder of $n files, nothing cached: answered in ${t:-?} s" test "${t:-99}" -le 7
check "idle again" w state idle 15
qa_done
