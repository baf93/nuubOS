#!/bin/sh
# measure.sh [SECONDS] : first day with the full system, by itself, no serial port: for one game of each
# system speed, CPU, clock, temperature, memory and battery use; then Home at rest at four backlight levels.
# Once: remove done to measure again. Results in /userdata/measure/ (results.csv, log.txt). Nothing personal in them: no names, Wi-Fi or addresses;
# games are listed by system. Started by S99measure on a test card (mkcard.sh), or by hand.
S=${1:-60}; O=/userdata/measure; mkdir -p $O; L=$O/log.txt
say() { echo "$(cut -d' ' -f1 /proc/uptime) $*" >> $L; sync; }
one() { for f in $1; do [ -r "$f" ] && { cat "$f"; return; }; done; echo 0; }
bat() { for p in /sys/class/power_supply/*; do [ "$(cat $p/type 2>/dev/null)" = Battery ] && { echo $p; return; }; done; }
BAT=$(bat); CPU=/sys/devices/system/cpu/cpufreq/policy0
busy() { awk '/^cpu /{t=0; for (i=2;i<=9;i++) t+=$i; print t-$5-$6, t}' /proc/stat; }
st() { nuubos-emuctl status 2>/dev/null | sed -n "s/^$1=//p"; }
# one line of averages while something runs: NAME
sample() {
	set -- "$1" $(busy); n=0; : > /tmp/m.samples
	while [ $n -lt $S ]; do sleep 2; n=$((n + 2))
		echo "$(st fps) $(one $CPU/scaling_cur_freq) $(one '/sys/class/thermal/thermal_zone0/temp') $(one $BAT/voltage_now) $(one $BAT/current_now) $(sed -n 's/^MemAvailable: *\([0-9]*\).*/\1/p' /proc/meminfo) $(awk '/^SwapTotal/{t=$2}/^SwapFree/{print t-$2}' /proc/meminfo)" >> /tmp/m.samples
	done
	awk -v name="$1" -v b0=$2 -v t0=$3 -v now="$(busy)" -v state="$(one $BAT/status)" '
		{ f+=$1; if (NR==1||$1<fm) fm=$1; c+=$2; if ($3>tm) tm=$3; v+=$4; a+=($5<0?-$5:$5); if (NR==1||$6<mm) mm=$6; if ($7>sw) sw=$7 }
		END { split(now,x," "); printf "%s,%.1f,%.1f,%.0f,%.0f,%.1f,%.3f,%.0f,%.0f,%.0f,%.0f,%s\n", name, f/NR, fm, 100*(x[1]-b0)/(x[2]-t0), c/NR/1000, tm/1000, v/NR/1e6, a/NR/1000, v/NR/1e6*a/NR/1000, mm/1024, sw/1024, state }' /tmp/m.samples >> $O/results.csv; sync
}
[ -s $O/results.csv ] || echo "what,fps,fps min,cpu %,MHz,C max,V,mA,mW,MB free min,MB swap,battery" > $O/results.csv
[ ! -e $O/done ] || exit 0
# after the first setup, with games on the card
while [ ! -e /run/nuubos/ui-ready ] || [ ! -s /run/nuubos/user/active ] || ! grep -q '^[0-9a-f]' /userdata/library/catalog.tsv 2>/dev/null; do sleep 5; done
sleep 60
say "start: $(sed -n 's/^VERSION_ID=//p' /etc/os-release) $(tr '\0' ' ' < /proc/device-tree/compatible | cut -d' ' -f1), boot $(cut -d' ' -f1 /proc/uptime) s"
OV=$(nuubos-emuctl settings | sed -n 's/^overlay=//p'); nuubos-emuctl set overlay 1 >/dev/null
sleep 20; sample home
# the first game of every system in the catalog (id, system, path), or the ids in games.txt; done ones are not repeated
if [ -s $O/games.txt ]; then cat $O/games.txt; else awk -F'\t' '!/^#/ && !seen[$2]++ { print $1, $2 }' /userdata/library/catalog.tsv; fi > /tmp/m.games
while read -r id sys; do
	grep -q "^$sys," $O/results.csv && continue
	# a game that hung the console last time is left out
	grep -q "^try $sys$" $O/tried.txt 2>/dev/null && { say "$sys: hung the console last time, skipped"; continue; }
	echo "try $sys" >> $O/tried.txt; sync
	t=$(cut -d' ' -f1 /proc/uptime); nuubos-emuctl launch "$id" new >/dev/null; i=0
	while [ "$(st state)" != running ] && [ $i -lt 60 ]; do sleep 1; i=$((i + 1)); done
	if [ "$(st state)" = running ]; then say "$sys: $(st core), started in $(awk -v a=$t '{printf "%.1f", $1 - a}' /proc/uptime) s"; sleep 12; sample "$sys"
	else say "$sys: did not start"; fi
	nuubos-emuctl quit >/dev/null; i=0
	while [ "$(st state)" != idle ] && [ $i -lt 30 ]; do sleep 1; i=$((i + 1)); done
	[ "$(st state)" = idle ] || say "$sys: did not close"
	sed -i "/^try $sys$/d" $O/tried.txt
done < /tmp/m.games
nuubos-emuctl set overlay "${OV:-0}" >/dev/null
for d in /sys/class/backlight/*; do [ -d "$d" ] || continue
	b=$(cat $d/brightness); m=$(cat $d/max_brightness)
	for p in 100 50 25 5; do echo $((m * p / 100)) > $d/brightness; sleep 5; sample "home light $p%"; done; echo $b > $d/brightness; break
done
dmesg | grep -vi 'wlan\|80211\|usb.*serial' | grep -iE 'error|fail|timeout|oops|warn' > $O/kernel.txt; say end; touch $O/done; sync
