#!/bin/sh
# First day on the Mini Flip, from the stock system: reads and saves, never writes to the internal flash.
# Everything goes to /mnt/SDCARD/nuubos-check. runtime.sh (not updater) because stock deletes the folder after updater.
D=/mnt/SDCARD/.tmp_update; O=/mnt/SDCARD/nuubos-check; T=/tmp/nb
mkdir -p $T $O/flash; cp $D/busybox $T/busybox; chmod +x $T/busybox; B=$T/busybox
FAST=0; [ -f $D/fast ] && FAST=1	# test in the emulator
say() { echo "$($B cut -d' ' -f1 /proc/uptime) $*" | $B tee -a $O/log.txt; [ -c /dev/ttyS0 ] && echo "NBCHECK $*" > /dev/ttyS0; }
show() { /customer/app/sdldisplay $D/$1.png >/dev/null 2>&1; }
save() { n=$1; shift; $B timeout -s KILL 20 "$@" > $O/$n 2>&1; }

show 1-lettura; say "start"
# 1. what the running system says about itself
save version.txt cat /proc/version; save cmdline.txt cat /proc/cmdline; save config.gz cat /proc/config.gz
for f in cpuinfo meminfo iomem interrupts partitions mtd modules mounts devices misc filesystems clocks; do save $f.txt cat /proc/$f; done
save kallsyms.txt cat /proc/kallsyms
save dmesg.txt $B dmesg; save ps.txt $B ps; save lsmod.txt $B lsmod
save input.txt cat /proc/bus/input/devices
save gpio.txt cat /sys/kernel/debug/gpio; save clk.txt cat /sys/kernel/debug/clk/clk_summary
save regmap.txt $B ls -R /sys/kernel/debug
save usb.txt $B sh -c 'for d in /sys/bus/usb/devices/*; do echo "$d $(cat $d/idVendor $d/idProduct $d/product $d/speed 2>/dev/null | tr "\n" " ")"; done'
save cpufreq.txt $B sh -c 'cd /sys/devices/system/cpu/cpu0/cpufreq; for f in *; do echo "$f: $(cat $f 2>&1)"; done; for f in /sys/devices/system/cpu/cpufreq/*; do [ -f $f ] && echo "$f: $(cat $f 2>&1)"; done'
save keys.txt $B sh -c 'for f in /sys/module/gpio_keys_polled/parameters/*; do echo "$f: $(cat $f 2>&1)"; done'
save axp.txt $B i2cdump -f -y 1 0x34 b
$B tar -czf $O/device-tree.tgz -C /proc/device-tree . 2>/dev/null
say "info saved"

# 2. the internal flash, twice, read only
ok=1
$B grep '^mtd' /proc/mtd | while read n size erase name; do
	n=${n%:}; i=${n#mtd}; name=$(echo $name | $B tr -d '"')
	[ -c /dev/${n}ro ] || $B mknod /dev/${n}ro c 90 $((i * 2 + 1))
	$B dd if=/dev/${n}ro of=$O/flash/$i-$name.bin bs=64k 2>/dev/null
	$B sync; a=$($B sha256sum < $O/flash/$i-$name.bin | $B cut -c1-64)
	b=$($B dd if=/dev/${n}ro bs=64k 2>/dev/null | $B sha256sum | $B cut -c1-64)
	want=$((0x$size)); got=$($B stat -c %s $O/flash/$i-$name.bin)
	if [ "$a" = "$b" ] && [ $want = $got ]; then r=OK; else r=DIFFERENT; fi
	echo "$r $n $name $got $a"
done > $O/flash.txt
$B grep -q DIFFERENT $O/flash.txt && ok=0; [ $($B grep -c ^OK $O/flash.txt) -ge 8 ] || ok=0
say "flash read twice: ok=$ok"

# 3. U-Boot known? environment where expected, with a good checksum?
boot=$O/flash/0-BOOT.bin
u=$($B head -c $((0x5f000)) $boot | $B sha256sum | $B cut -c1-64)
case $u in
0127b674e435d90f35d7c9864b4cac09df58171f0dd8c2e3492500765d5e4595) uboot="2025 (202510011046), tried" ;;
94e47760e0091ad31fe59c9d1f67f47f8c6e1174343830192e83656ecb1edb56) uboot="2026 (202611292307), tried" ;;
*) uboot="UNKNOWN: do not install" ;;
esac
$B dd if=$boot of=$T/env bs=4096 skip=95 count=1 2>/dev/null
want=$($B hexdump -v -n 4 -e '1/4 "%08x"' $T/env)
got=$($B tail -c +5 $T/env | $B crc32 | $B cut -d' ' -f1)
$B tail -c +5 $T/env | $B tr '\0' '\n' | $B grep = > $O/uboot-env.txt
[ -n "$got" ] && [ "$(echo $want | $B wc -c)" = 9 ] && [ "$want" = "$got" ] && env="good" || env="BAD ($want, $got): do not install"
{ echo "flash read twice, same: $([ $ok = 1 ] && echo yes || echo NO)"; echo "U-Boot: $uboot"; echo "environment at 0x5f000: $env"; $B grep -E "^(bootcmd|miyoo_version|dispout)=" $O/uboot-env.txt; } > $O/SUMMARY.txt
say "uboot: $uboot; env: $env"; $B sync

# 4. keys and lid: raw input events, lid and headphone pins
show 2-tasti; say "keys"
# 45 = headphones; 58 59 74 = pads that stay on in deep sleep: does one of them follow the lid (35) too?
for g in 45 58 59 74; do [ -d /sys/class/gpio/gpio$g ] || echo $g > /sys/class/gpio/export; done 2>/dev/null
axpirq() { for r in 0x48 0x49 0x4a 0x4b 0x4c; do $B i2cget -f -y 1 0x34 $r b; done | $B tr '\n' ' '; }
pids=
for e in /dev/input/event*; do $B cat $e > $O/keys-${e##*/}.bin & pids="$pids $!"; done
n=300; [ $FAST = 1 ] && n=20
while [ $n -gt 0 ]; do
	echo "$($B cut -d' ' -f1 /proc/uptime) lid $($B cat /sys/devices/soc0/soc/soc:hall-mh248/hallvalue) hp $($B cat /sys/class/gpio/gpio45/value) pm $(for g in 58 59 74; do $B cat /sys/class/gpio/gpio$g/value; done | $B tr '\n' ' ')axp $(axpirq)"
	$B usleep 200000; n=$((n - 1))
done > $O/lid.txt 2>&1
kill $pids 2>/dev/null
say "keys done"

# 5. what the console uses: raw AXP registers (0 status, 78-7d voltage/charge/discharge current, 82 ADC, b9 percent)
axp() { echo "$($B cut -d' ' -f1 /proc/uptime) $1 $(for r in 0x00 0x01 0x78 0x79 0x7a 0x7b 0x7c 0x7d 0x82 0xb9 0xb8 0xe0 0xe1 0xe2 0xe3; do $B i2cget -f -y 1 0x34 $r b; done | $B tr '\n' ' ')duty $($B cat $P/duty_cycle 2>/dev/null) mhz $($B cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq 2>/dev/null)"; }
P=/sys/class/pwm/pwmchip0/pwm0
if [ ! -d $P ]; then echo 0 > /sys/class/pwm/pwmchip0/export; echo 800 > $P/period; echo 100 > $P/duty_cycle; echo 1 > $P/enable; fi
old=$($B cat $P/duty_cycle); show 3-batteria; say "power"
for d in 100 50 4 0; do
	echo $d > $P/duty_cycle; $B sleep 5
	n=20; [ $FAST = 1 ] && n=1
	while [ $n -gt 0 ]; do axp "test-$d"; $B sleep 2; n=$((n - 1)); done
done > $O/power.txt 2>&1
echo ${old:-60} > $P/duty_cycle
say "power done"; $B sync

# which pad does the AXP's interrupt pull? Each plug in or out: all pads read with the interrupt waiting, and again once cleared (the pads that differ both times)
pads() { a=$((0x1f207800)); while [ $a -lt $((0x1f207a00)) ]; do $B devmem $a 16; a=$((a + 4)); done; for a in 0x1f001e00 0x1f002800; do a=$((a)); e=$((a + 0x200)); while [ $a -lt $e ]; do $B devmem $a 16; a=$((a + 4)); done; done; }
plug() { # after a change of the charger, WHEN
	echo "== $($B cut -d' ' -f1 /proc/uptime) charger $1, waiting: $(axpirq)"; pads > $T/p1
	for r in 0x48 0x49 0x4a 0x4b 0x4c; do $B i2cset -f -y 1 0x34 $r 0xff b; done; $B usleep 20000
	echo "cleared: $(axpirq), pads read: $($B grep -c ^0x $T/p1)"; pads > $T/p2; $B cat -n $T/p1 > $T/n1; $B cat -n $T/p2 > $T/n2; $B diff $T/n1 $T/n2
}
$B i2cset -f -y 1 0x34 0x40 $(printf '0x%02x' $(( $($B i2cget -f -y 1 0x34 0x40 b) | 0x6c ))) b
[ $FAST = 1 ] && plug test >> $O/charger-irq.txt 2>&1
( w=$(( $($B i2cget -f -y 1 0x34 0x00 b) & 0x50 )); c=0; while [ $c -lt 12 ]; do $B sleep 1; x=$(( $($B i2cget -f -y 1 0x34 0x00 b) & 0x50 )); [ $x = $w ] && continue; w=$x; c=$((c + 1)); plug "$w" >> $O/charger-irq.txt 2>&1; $B sync; done ) >/dev/null 2>&1 &

# 6. go on with the stock system, and keep noting what it uses (3 hours at most)
$B mv $D /mnt/SDCARD/nuubos-check/script-done
D=$O/script-done; show 4-finito
( n=1080; while [ $n -gt 0 ]; do axp "stock lid $($B cat /sys/devices/soc0/soc/soc:hall-mh248/hallvalue)" >> $O/power-stock.txt 2>&1; $B sleep 10; [ $((n % 6)) = 0 ] && $B sync; n=$((n - 1)); done ) >/dev/null 2>&1 &
$B sync; say "end"; $B sleep 8
