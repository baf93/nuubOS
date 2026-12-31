#!/bin/bash
# again.sh NAME TIMES SECS ID... : opens the games in turn TIMES times, each SECS seconds; says when one ends by itself and what the kernel noted
cd ~/nuubos-diag/miniflip/full; n=$1; T=$2; S=$3; shift 3; ids=("$@")
q() { python3 -I sh.py $n $1 "$2" | tr -d '\r'; }
q 5 'echo 1 > /proc/sys/kernel/print-fatal-signals; dmesg -c >/dev/null' >/dev/null
for i in $(seq $T); do id=${ids[$(((i-1)%${#ids[@]}))]}
  q 6 "nuubos-systemctl activity; nuubos-emuctl launch $id new" | grep -aE '^ERR'; sleep $S
  s=$(q 4 'nuubos-emuctl status' | grep -aE '^state=' | head -1); echo "$i $id $s"
  [ "$s" = state=running ] || q 6 'cut -d. -f1 /proc/uptime; dmesg | tail -40; ls -la /run/nuubos/diagnostics' | grep -v root@
  q 25 'nuubos-emuctl quit' >/dev/null; for j in 1 2 3 4 5 6 7 8; do q 3 'nuubos-emuctl status' | grep -qa '^state=idle' && break; sleep 1; done
done; echo end
