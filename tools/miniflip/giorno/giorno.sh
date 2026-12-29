# giorno.sh : first start of our kernel on a console, no serial port: tells on the screen what to do, results in prova/ on the card (init, test=giorno)
# A step that hangs the console is found at the next start (begun, never ended), marked and skipped.
FAST=0; grep -q ' fast' /proc/cmdline && FAST=1
C=/tmp/card; mkdir -p $C; mount -t vfat /dev/mmcblk0p1 $C || { echo "SCHEDA NON LEGGIBILE" > /dev/tty1; echo "T FAIL card"; sleep 1000; }
rm -f $C/nuubos/tries; O=$C/prova; mkdir -p $O; sync
# done already: this start measures the sleep
if [ -e $O/finita ]; then umount $C; . /misure.sh; fi
 touch $O/stato.txt; dmesg -n 4; dmesg > $O/avvio-$(grep -c . $O/stato.txt).txt; sync
S=; grep -q ttyS0 /proc/cmdline && S=1
say() { [ ! "$S" ] || echo "$*"; echo "$(cut -d' ' -f1 /proc/uptime) $*" >> $O/diario.txt; echo "$*" > /dev/tty1; sync; }
R=; for x in /sys/class/rtc/rtc*; do grep -q msc313 $x/name && R=$x; done; hwclock -w -u -f /dev/${R##*/} 2>/dev/null
wt() { [ $FAST = 1 ] && sleep 1 || sleep $1; }
step() { # NAME FUNCTION
	grep -q "^fine $1 " $O/stato.txt && return
	if grep -q "^inizio $1$" $O/stato.txt; then say "BLOCCATA la volta scorsa: $1 (saltata)"; echo "fine $1 BLOCCATA" >> $O/stato.txt; sync; return; fi
	echo "inizio $1" >> $O/stato.txt; echo > /dev/tty1; say "== $1"
	if $2; then t=ok; else t=ERRORE; fi
	echo "fine $1 $t" >> $O/stato.txt; say "   $1: $t"
}
info() {
	mount -t debugfs d /sys/kernel/debug 2>/dev/null
	{ uname -a; cat /proc/cmdline /proc/cpuinfo /proc/meminfo /proc/interrupts /proc/bus/input/devices /proc/asound/cards; cat /sys/kernel/debug/gpio /sys/kernel/debug/devices_deferred /sys/kernel/debug/clk/clk_summary /sys/kernel/debug/regulator/regulator_summary /sys/kernel/debug/pwm; for p in /sys/class/power_supply/*/uevent; do cat $p; done; cat /sys/class/thermal/thermal_zone*/temp; } > $O/sistema.txt 2>&1
	say "   processori: $(grep -c ^processor /proc/cpuinfo), temperatura $(cat /sys/class/thermal/thermal_zone0/temp), batteria $(cat /sys/class/power_supply/*battery*/capacity 2>/dev/null) %"
	[ $(grep -c ^processor /proc/cpuinfo) = 2 ]
}
card() { dd if=/dev/urandom of=/tmp/r bs=64k count=64 2>/dev/null; cp /tmp/r $O/r.bin && sync && echo 3 > /proc/sys/vm/drop_caches && cmp /tmp/r $O/r.bin; k=$?; rm -f $O/r.bin /tmp/r; return $k; }
picture() {
	say "   Fra poco un'immagine: FAI UNA FOTO. Strisce: bianco giallo azzurro verde viola rosso blu grigio;"; say "   e in basso a sinistra un rettangolo rosso."
	wt 6; cat /screen-752-180.raw > /dev/fb0; k=$?; wt 10; clear > /dev/tty1; return $k
}
light() { cd /sys/class/backlight/*/ || return 1; m=$(cat max_brightness); o=$(cat brightness); say "   La luce sale piano: guarda se e' regolare e ASCOLTA se ronza."; for i in $(seq 0 $m); do echo $i > brightness || return 1; [ $FAST = 1 ] && usleep 200000 || sleep 2; done; echo $o > brightness; cd /; }
sound() { say "   Due note, una bassa e una alta, un secondo l'una."; wt 2; prove suono; }
phones() { say "   Se hai le cuffie con l'adattatore: collegale ora (10 secondi)."; wt 10; say "   Le note devono uscire SOLO dalle cuffie."; prove suono; k=$?; grep -iE "ttl2[56]" /sys/kernel/debug/gpio >> $O/diario.txt; say "   Ora stacca le cuffie."; wt 5; return $k; }
rumble() { say "   Tre vibrazioni."; prove vibra; }
keys() { say "   Premi il tasto scritto, uno alla volta (10 secondi per ognuno)."; { prove tasti $([ $FAST = 1 ] && echo 3 || echo 10); echo $? > /tmp/k; } 2>&1 | tee -a $O/diario.txt /dev/tty1 $([ ! "$S" ] || echo /dev/ttyS0) > /dev/null; return $(cat /tmp/k); }
usbwifi() { say "   USB: $(cat /sys/bus/usb/devices/*/product 2>/dev/null | tr '\n' ',')"; cat /sys/bus/usb/devices/*/idProduct 2>/dev/null | grep -q f179; }
lid() { for d in /sys/class/input/event*; do grep -q lid $d/device/name && echo /dev/input/${d##*/}; done; }
# asleep on the lid, awake when it opens (or with $1 = power, asleep by itself, awake with the key)
nap() {
	l=$(lid); [ "$l" ] || return 1; : > /tmp/lid; cat $l > /tmp/lid & p=$!; sleep 1
	if [ $1 = lid ]; then say "   CHIUDI il coperchio, conta fino a 10, RIAPRI: deve riaccendersi da solo."; echo "T LID"; i=0
		while [ ! -s /tmp/lid ] && [ $i -lt 300 ]; do usleep 100000; i=$((i + 1)); done; [ -s /tmp/lid ] || { say "   il coperchio non si sente"; kill $p; return 1; }
	else say "   Fra 3 secondi si addormenta. Conta fino a 10, poi un tocco a POWER. Coperchio aperto."; wt 3; echo "T PWR"; fi
	b=$(cat $R/since_epoch); c=$(cat /sys/power/wakeup_count); echo $c > /sys/power/wakeup_count; echo mem > /sys/power/state 2>/tmp/e; k=$?
	say "   dormito $(( $(cat $R/since_epoch) - b )) s, svegliata da:$(grep "^ *$(cat /sys/power/pm_wakeup_irq 2>/dev/null):" /proc/interrupts | tr -s ' ') $(cat /tmp/e)"
	sleep 1; kill $p; dmesg | tail -60 > $O/sonno-$1.txt; card || { say "   la scheda dopo il sonno NON va"; return 1; }; return $k
}
naplid() { nap lid; }
naplid2() { nap lid && prove suono; }
nappower() { nap power; }
clear > /dev/tty1; say "nuubOS, prove del primo giorno ($(uname -r)). Niente viene scritto nella console."
say "Se si blocca: tieni premuto Power 10 secondi e riaccendi, riparte dalla prova dopo."
wt 5
step informazioni info
step scheda card
step immagine picture
step luce light
step suono sound
step cuffie phones
step vibrazione rumble
step tasti keys
step wifi-usb usbwifi
step sonno-coperchio naplid
step sonno-coperchio-2 naplid2
step sonno-power nappower
step scheda-dopo card
dmesg > $O/fine.txt; echo > /dev/tty1; grep '^fine' $O/stato.txt > /dev/tty1; say "FINITO. Risultati nella cartella prova della scheda. Si spegne fra 30 secondi."; : > $O/finita
grep '^fine' $O/stato.txt | sed 's/^/T /'; echo "T END"; wt 30; sync; umount $C; poweroff -f
