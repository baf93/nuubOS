#!/bin/bash
# heavy.sh NAME ID TAG SECS : opens a game, then memory, swap, frames and a picture; quits it
cd ~/nuubos-diag/miniflip/full; n=$1
for i in 1 2 3 4 5 6 7 8; do python3 -I sh.py $n 5 'nuubos-emuctl status' | grep -qa '^state=idle' && break; sleep 2; done
python3 -I sh.py $n 6 "nuubos-systemctl activity; echo 3 > /proc/sys/vm/drop_caches; nuubos-emuctl launch $2 new" | grep -a -iE '^(ok|err|state)' ; sleep $4
python3 -I sh.py $n 12 'nuubos-emuctl status | grep -E "^(state|core|fps|error|paused)"; for p in $(pidof retroarch nuubui-home nuubos-quick-menu); do echo "$(cat /proc/$p/comm) $(grep -E "VmHWM|VmRSS|RssAnon|VmSwap" /proc/$p/status | tr -s "\n\t " " ")"; done; free -k | tail -2; cat /proc/pressure/memory; grep -E "pswpin|pswpout|oom_kill " /proc/vmstat; dmesg | grep -i "out of memory" | tail -2' | grep -aE '^(state|core|fps|err|paus|retro|nuub|Mem|Swap|some|full|pswp|oom|\[)' | grep -v root@
python3 -I sh.py $n .8 "@screendump $n-$3.ppm" >/dev/null; magick $n-$3.ppm -rotate 180 -resize 400x $n-$3.png
python3 -I sh.py $n 10 'nuubos-emuctl quit' | grep -aE '^(OK|ERR)'
