# title: Menu button in a port: the Quick Menu's by default; with the port's option a tap is the game's menu button and a hold opens the Quick Menu; kept for the port, gone after it
# level: nightly
# layer: D
# needs: qa-profile evdev-press qa-sock
# timeout: 120
# covers: daemon:portsd:MENU_KEY daemon:inputd:MENUKEY
qa_needs evdev-press qa-sock
qa_require_idle
qa_in_qa_profile || { qa_bad "not in the QA profile"; qa_done; }
ps() { remote 'nuubos-portsctl status' | kv "$1"; }
[ "$(ps state)" = idle ] || qa_skip "a port is running"
root="$(remote 'nuubos-libraryctl status' | kv ports_root)"; root="${root:-/userdata/roms/ports}"
name='QA Menu Test.sh'; log="$root/qa-menu/log"
in_menu() { qsock inputd STATUS | kv "$1"; }
wait_for() { local want="$1" i; shift; for i in $(seq 1 16); do [ "$("$@")" = "$want" ] && return 0; sleep 0.5; done; return 1; }
press() { remote "/tmp/evdev-press gpio-keys-gamepad 316 $1" >/dev/null 2>&1; sleep 0.6; }
guides() { remote "grep -c '^316 1' '$log'" | head -n1; }
had_home=0; remote "[ -e '$root/.nuubos' ]" && had_home=1
clean="nuubos-portsctl status | grep -q '^port=QA Menu Test' && nuubos-portsctl quit; rm -rf '$root/$name' '$root/qa-menu'; f='$root/.nuubos/menu-button'; [ -f \"\$f\" ] && { grep -vxF '$name' \"\$f\" > \"\$f.qa\"; if [ -s \"\$f.qa\" ]; then mv \"\$f.qa\" \"\$f\"; else rm -f \"\$f\" \"\$f.qa\"; fi; }; [ $had_home = 1 ] || rm -rf '$root/.nuubos'; for id in \$(grep -F 'ports/$name' /userdata/library/catalog.tsv | cut -f1); do nuubos-libraryctl delete \$id confirm; done; true"
qa_restore "$clean"
qa_touched "test port '$name' in $root, removed after"
remote "mkdir -p '$root/qa-menu' && cat > '$root/$name'" <<'PORT'
#!/bin/bash
# nuubOS QA test port: writes the buttons of the game controller it sees.
exec python3 -I - /roms/ports/qa-menu/log <<'PY'
import glob, os, select, struct, sys, time
out = open(sys.argv[1], 'w', buffering=1)
fds = []
for p in glob.glob('/dev/input/event*'):
    try:
        fds.append(os.open(p, os.O_RDONLY | os.O_NONBLOCK))
    except OSError:
        pass
out.write('ready %d\n' % len(fds))
end = time.time() + 90
while time.time() < end:
    for f in select.select(fds, [], [], 1)[0]:
        data = os.read(f, 24 * 64)
        for i in range(0, len(data) - 23, 24):
            _, _, kind, code, value = struct.unpack('qqHHi', data[i:i + 24])
            if kind == 1:
                out.write('%d %d\n' % (code, value))
PY
PORT
remote "chmod +x '$root/$name'"
start() {
    remote "rm -f '$log'; nuubos-portsctl launch '$name'" | grep -q '^OK' || return 1
    for _ in $(seq 1 20); do remote "grep -q '^ready [1-9]' '$log' 2>/dev/null" && return 0; sleep 0.5; done
    return 1
}
check "test port runs and sees a controller" start || { qa_log "$(remote "cat '$log'; tail -5 /run/nuubos/ports.log" 2>&1)"; qa_done; }
check "a port has the Game Menu row" test "$(ps game_menu)" = 1
check "at first Menu is the Quick Menu's (menu_key=0)" test "$(ps menu_key)" = 0
press 100
check "a press opens the Quick Menu" wait_for 1 in_menu menu_open
press 100
check "and closes it" wait_for 0 in_menu menu_open
check "the port saw no menu button" test "$(guides)" = 0
check "MENU_KEY 1" test "$(qsock portsd 'MENU_KEY\t1')" = OK
check "inputd: the button is the game's" wait_for game in_menu menu_key
press 100
check "a tap reaches the port once ($(guides))" test "$(guides)" = 1
check "and does not open the Quick Menu" test "$(in_menu menu_open)" = 0
press 900
check "holding opens the Quick Menu" wait_for 1 in_menu menu_open
check "and is not a press for the port" test "$(guides)" = 1
press 100
check "Menu closes it" wait_for 0 in_menu menu_open
remote 'nuubos-portsctl quit' >/dev/null
check "quit, idle" wait_for idle ps state
check "the button is the system's again" wait_for system in_menu menu_key
check "second start" start
check "the choice was kept for this port" wait_for game in_menu menu_key
remote 'nuubos-portsctl quit' >/dev/null
check "quit, idle" wait_for idle ps state
remote "$clean" >/dev/null
qa_done
