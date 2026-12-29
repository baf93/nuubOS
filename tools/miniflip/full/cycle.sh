#!/bin/bash
# cycle.sh NAME good|bad : waits for Home, installs that update, restarts, waits for Home again; prints what runs then
cd ~/nuubos-diag/miniflip/full; n=$1; k=$2
sh_() { python3 -I sh.py $n ${2:-8} "$1" | tr -d '\r' | grep -a '^@@'; }
home() { for i in $(seq 90); do sh_ 'echo "@@ $(ls /run/nuubos/ui-ready 2>/dev/null)"' 5 | grep -q ui-ready && return; sleep 4; done; echo "no Home"; tail -5 $n.log; exit 1; }
what() { sh_ 'echo "@@ $(grep -o "nuubos.slot=." /proc/cmdline) $(sed -n "s/^VERSION_ID=//p" /etc/os-release) $(nuubos-update-apply status | tr "\n" " ") up $(cut -d. -f1 /proc/uptime)"' 10; }
home; echo "before: $(what)"
sh_ "ls /ota >/dev/null && (setsid sh /ota/try.sh $k >/dev/null 2>&1 &)" 3
for i in $(seq 120); do sleep 8; r=$(sh_ 'echo "@@ $(tail -n 2 /state/try.log | tr "\n" " ")"' 5); case "$r" in *rc=*) break ;; esac; done; echo "install: $r"
sh_ 'echo "@@ $(grep -v progress /state/try.log | tr "\n" ";")"'; echo "after: $(what)"
[ "$3" = off ] && { sh_ "nuubos-systemctl poweroff" 3; exit; }
sh_ "(setsid nuubos-systemctl restart >/dev/null 2>&1 &)" 3; sleep 30; home; sleep 15; echo "restarted: $(what)"
