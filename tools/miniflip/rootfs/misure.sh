# misure.sh : what the console uses asleep, one step after the other, alone (started by init with test=measure)
# Steps: each sleep level many times with the RAM checked, then an hour asleep at each level, woken by the clock.
# A step that hangs the console is found at the next start (begun, never ended), marked and skipped.
FAST=0; grep -q ' fast' /proc/cmdline && FAST=1
S=3600; N=20; A=600; [ $FAST = 1 ] && { S=8; N=2; A=5; }
mount -t vfat /dev/mmcblk0p1 /mnt || { echo "T FAIL measure: card"; exit; }
O=/mnt/misure; mkdir -p $O; touch $O/stato.txt; dmesg -n 4
grep -q ttyS0 /proc/cmdline && S0=1
say() { [ ! "$S0" ] || echo "$*"; echo "$(cut -d' ' -f1 /proc/uptime) $*" >> $O/diario.txt; echo "$*" > /dev/tty1 2>/dev/null; sync; }
r() { i2cget -f -y 1 0x34 $1 b 2>/dev/null || echo 0x00; }
# 1.456 mAh a count (to be confirmed on the console), if the gauge says it is valid (bit 7)
coul() { a=$(r 0xe2); b=$(r 0xe3); echo $(( ((a & 0x7f) << 8) | b )); }
bat() { for p in /sys/class/power_supply/*/; do [ "$(cat $p/type)" = Battery ] && echo "$(cat $p/status),$(cat $p/capacity),$(cat $p/voltage_now),$(cat $p/current_now 2>/dev/null)" && return; done; echo ,,,; }
raw() { for x in 0x00 0x01 0xb8 0xb9 0xe0 0xe1 0xe2 0xe3 0xe4 0xe5; do printf '%s ' $(r $x); done; }
par() { echo $2 > /sys/module/$1; [ "$(cat /sys/module/$1)" = "$2" ]; }
level() { par pm_ssd20xd/parameters/sleep_level $1 && par blocks_ssd20xd/parameters/sleep $2; }
# asleep for $1 seconds; anything that wakes it earlier is noted and it goes back to sleep
nap() {
	e=$(( $(cat $C/since_epoch) + $1 )); woken=0; fail=0
	while :; do
		l=$(( e - $(cat $C/since_epoch) )); [ $l -lt 2 ] && break
		echo 0 > $C/wakealarm; echo +$l > $C/wakealarm || { fail=99; break; }
		echo mem > /sys/power/state 2>/dev/null || { fail=$((fail + 1)); [ $fail -gt 5 ] && break; sleep 1; continue; }
		[ $(( e - $(cat $C/since_epoch) )) -gt 1 ] && { woken=$((woken + 1)); say "  svegliata prima: $(grep "^ *$(cat /sys/power/pm_wakeup_irq):" /proc/interrupts | tr -s ' ')"; [ $woken -gt 20 ] && break; }
	done
	[ $fail = 0 ]
}
charger() { while [ "$(bat | cut -d, -f1)" != Discharging ]; do [ $FAST = 1 ] && break; say "STACCA IL CARICATORE per misurare"; sleep 10; done; }
step() { # NAME FUNCTION ARGS...
	n=$1; shift
	grep -q "^fine $n " $O/stato.txt && return
	if grep -q "^inizio $n$" $O/stato.txt; then say "BLOCCATA la volta scorsa: $n (saltata)"; echo "fine $n BLOCCATA" >> $O/stato.txt; sync; return; fi
	echo "inizio $n" >> $O/stato.txt; say "Prova: $n"
	if "$@"; then t=ok; else t=ERRORE; fi
	echo "fine $n $t" >> $O/stato.txt; say "  $n: $t"
}
again() { # LEVEL BLOCKS : short sleeps, RAM and card the same afterwards
	level $1 $2 || return 1
	m=$(md5sum < /tmp/ram); i=0
	while [ $i -lt $N ]; do i=$((i + 1)); nap 4 || return 1; [ "$(md5sum < /tmp/ram)" = "$m" ] || { say "  RAM CAMBIATA al sonno $i"; return 1; }; done
	echo 3 > /proc/sys/vm/drop_caches; [ "$(md5sum < $O/prova.bin)" = "$m" ]
}
use() { # LEVEL BLOCKS SECONDS ("-" = awake with the screen off)
	charger
	if [ $1 = - ]; then echo 4 > /sys/class/graphics/fb0/blank; else level $1 $2 || return 1; fi
	sleep 5; c=$(coul); b=$(bat); w=$(raw); t=$(cat $C/since_epoch); k=0; woken=0
	if [ $1 = - ]; then sleep $3; else nap $3 || k=1; fi
	t=$(( $(cat $C/since_epoch) - t )); d=$(( c - $(coul) )); [ $t -gt 0 ] || t=1
	echo 0 > /sys/class/graphics/fb0/blank
	echo "$n,$t,$d,$(( d * 1456 * 36 / 10 / t )),$b,$(bat),$woken,$w,$(raw)" >> $O/misure.csv; sync
	say "  $t s: $d scatti, circa $(( d * 1456 * 36 / 10 / t )) mA; batteria $b -> $(bat)"
	return $k
}
C=; for x in /sys/class/rtc/rtc*; do grep -q msc313 $x/name && C=$x; done
[ "$C" ] || { say "ERRORE: niente orologio con sveglia"; exit; }
echo enabled > $C/device/power/wakeup; hwclock -w -u -f /dev/${C##*/} || say "orologio non impostato"
[ -s $O/misure.csv ] || echo "prova,secondi,scatti,mA circa,stato,percento,uV,uA,stato dopo,percento dopo,uV dopo,uA dopo,risvegli,registri prima,registri dopo" > $O/misure.csv
# this kernel has started, so it may start again by itself after a hang, until the end
if [ -d /mnt/nuubos/tmp_update ] && [ ! -d /mnt/.tmp_update ]; then mv /mnt/nuubos/tmp_update /mnt/.tmp_update; fi
dd if=/dev/urandom of=/tmp/ram bs=1M count=24 2>/dev/null; cp /tmp/ram $O/prova.bin; sync
say "Misure del sonno. Lascia il coperchio APERTO e non toccare i tasti: si sveglia da sola."
say "Se resta spenta per piu' di 2 ore: tieni premuto Power 10 secondi, poi riaccendi."
engine() { mkdir -p $O/2d; cd $O/2d; getest $([ $FAST = 1 ] && echo 2 || echo 60) > /tmp/ge; g=$?; cd /; cat /tmp/ge >> $O/diario.txt; ! grep FAIL /tmp/ge && return $g; }
step disegno-2d engine
# the panel off and on, with and without its reset; the picture has to be looked at
panel() {
	q=/sys/module/panel_miyoo_mini_flip/parameters/quick_wake; [ -f $q ] || return 1; k=0
	for v in 0 1; do
		echo $v > $q; i=0
		while [ $i -lt 5 ]; do i=$((i + 1))
			echo 4 > /sys/class/graphics/fb0/blank; sleep 1; a=$(cut -d' ' -f1 /proc/uptime); echo 0 > /sys/class/graphics/fb0/blank || k=1; b=$(cut -d' ' -f1 /proc/uptime)
			say "  schermo acceso (veloce=$v) in $(echo "$a $b" | sed 's/\.//g' | while read x y; do echo $((y - x))0; done) ms"
			[ $FAST = 1 ] || sleep 2
		done
		[ $FAST = 1 ] || { say "  GUARDA: i colori e l'immagine sono giusti? (veloce=$v, 8 secondi)"; [ ! -f /screen-752-180.raw ] || cat /screen-752-180.raw > /dev/fb0; sleep 8; }
	done
	echo 0 > $q; return $k
}
step schermo-veloce panel
step sonni-livello0 again 0 0
step sonni-livello1 again 1 0
step sonni-livello2 again 2 0
for x in 1 2 4 8; do step sonni-blocco$x again 0 $x; done
step uso-sveglia-schermo-spento use - 0 $A
step uso-livello0 use 0 0 $S
step uso-livello1 use 1 0 $S
step uso-livello2 use 2 0 $S
step uso-livello2-blocchi use 2 15 $S
echo 63 > /sys/module/blocks_ssd20xd/parameters/off
step sonni-tutto-spento again 2 15
step uso-tutto-spento use 2 15 $S
[ -d /mnt/.tmp_update ] && mv /mnt/.tmp_update /mnt/nuubos/tmp_update
rm -f $O/prova.bin; dmesg | tail -200 > $O/dmesg.txt
say "FINITO. Risultati nella cartella misure della scheda."; grep -c . $O/stato.txt; umount /mnt
echo "T END"; [ $FAST = 1 ] && poweroff -f
while :; do sleep 60; done
