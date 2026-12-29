# title: The console's own ports, KOReader and external applications: each one starts, draws, takes the D-pad and quits clean
# level: rc
# layer: D
# needs: qa-profile evdev-press drm-grab
# timeout: 1500
# covers: daemon:portsd:LAUNCH_APP
# Only the D-pad is pressed: no port starts a game or saves because of it.
qa_needs evdev-press drm-grab
qa_require_idle
qa_in_qa_profile || { qa_bad "not in the QA profile"; qa_done; }
ps() { remote 'nuubos-portsctl status' | kv "$1"; }
[ "$(ps state)" = idle ] || qa_skip "a port is running"
root="$(remote 'nuubos-libraryctl status' | kv ports_root)"; root="${root:-/userdata/roms/ports}"
pid="$(ui_pid)"
# port_drawn SHOT: a picture of the port's own: not Home's, more than one
# colour (small games draw with three or four).
port_drawn() {
    python3 - "$QA_RUN/shots/$1.ppm" "$QA_RUN/shots/port-home.ppm" <<'P'
import sys
a, h = (open(p, 'rb').read().split(b'\n', 3)[3] for p in sys.argv[1:3])
n = range(0, len(a) - 2, 3 * 23)
px = [a[i:i + 3] for i in n]
top = max(px.count(c) for c in set(px[::97])) / len(px)
home = sum(a[i:i + 3] == h[i:i + 3] for i in n) / len(px) if len(a) == len(h) else 0
print('%d colours, %.0f%% of one, %.0f%% as Home' % (len(set(px)), top * 100, home * 100))
sys.exit(0 if len(set(px)) > 1 and top < 0.995 and home < 0.6 else 1)
P
}
export -f port_drawn
ui_shot port-home
{
    remote "cd '$root' && ls -1 *.sh 2>/dev/null" | sed 's/^/launch\t/'
    remote 'cat /userdata/applications/*.app 2>/dev/null' | sed -n 's/^ID=//p' | tr -d '"' | sed 's/^/launch-app\t/'
    remote '[ -d /userdata/apps/koreader ] && echo koreader' | sed 's/^/launch-app\t/'
} > "$QA_RUN/ports.list"
# KOReader's selection needs something to move on.
books="mkdir -p /userdata/books; cd /userdata/books"
grep -q koreader "$QA_RUN/ports.list" && remote "$books && echo a > qa-port-3-a.txt && echo b > qa-port-3-b.txt"
trap 'remote "$books && rm -f qa-port-3-a.txt qa-port-3-b.txt"' EXIT
[ -s "$QA_RUN/ports.list" ] || qa_skip "no port and no application on this console"
n=0
while IFS=$'\t' read -r verb name <&3; do
    n=$((n + 1)); s="port$n"
    [ -n "${QA_PORTS:-}" ] && ! grep -qE "$QA_PORTS" <<<"$name" && continue
    if [ "$verb" = launch ]; then
        dir="$(remote "sed -n 's/^GAMEDIR=.*ports\/\([^\"]*\)\"*\$/\1/p' '$root/$name' | head -n1" </dev/null)"
        if [ -n "$dir" ] && ! remote "[ -d '$root/$dir' ]" </dev/null; then qa_log "$name: its folder $dir is not on the console, not tried"; continue; fi
    fi
    out="$(remote "nuubos-portsctl $verb '$name'" </dev/null)"
    check "$name: launch ($out)" grep -q '^OK' <<<"$out" || continue
    # A port whose game files are not there (only the launcher left) ends at once.
    r="$(ui_shot_until "$s-a" "${QA_PORT_WAIT:-45}" port_drawn "$s-a")"
    ok=$?; check "$name: draws: $r" test $ok = 0
    [ $ok = 0 ] || remote "tail -40 '$root/${dir:-.}/log.txt'; tail -20 /run/nuubos/portsd.log /run/nuubos/ports.log" </dev/null > "$QA_RUN/logs/$s.txt" 2>&1
    check "$name: still running" test "$(ps state)" = running || continue
    for k in 545 544 547 546; do remote "/tmp/evdev-press gpio-keys-gamepad $k 150" </dev/null >/dev/null 2>&1; sleep 0.4; done
    # KOReader's file list: the selection moves (its buttons were dead when the
    # seat had no keyboard: SDL gives a window without focus no gamepad).
    if [ "$name" = koreader ]; then
        # Once more Down: the four presses above end where they began.
        remote "/tmp/evdev-press gpio-keys-gamepad 545 150" </dev/null >/dev/null 2>&1; sleep 0.8
        ui_shot "$s-b"
        check "$name: the D-pad changes the picture" bash -c "! cmp -s '$QA_RUN/shots/$s-a.ppm' '$QA_RUN/shots/$s-b.ppm'"
    fi
    check "$name: runs on after the D-pad" test "$(ps state)" = running
    t0="$(date +%s%N)"; remote 'nuubos-portsctl quit' </dev/null >/dev/null
    for _ in $(seq 1 40); do [ "$(ps state)" = idle ] && break; sleep 0.5; done
    check "$name: quit, idle again ($(( ($(date +%s%N) - t0) / 1000000 )) ms)" test "$(ps state)" = idle || break
    for _ in $(seq 1 20); do [ "$(ui_ctx)" = home ] && break; sleep 0.25; done
    check "$name: Home is back" test "$(ui_ctx)" = home
done 3< "$QA_RUN/ports.list"
check "nuubUI never restarted" test "$(ui_pid)" = "$pid"
qa_done
