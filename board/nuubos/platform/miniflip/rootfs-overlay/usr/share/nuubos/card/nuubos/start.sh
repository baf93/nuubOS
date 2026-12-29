#!/bin/sh
# Starts nuubOS from the stock system at every power on (boot/nuubos.ko runs
# this). Nothing is written to the internal flash. Coming back from here = the
# stock system goes on: MENU held, two starts in a row that did not get to
# Home, or an error.
# NUUBOS_TEST: a folder in place of /, for the host test.
R=$NUUBOS_TEST; C=$R/mnt/SDCARD; N=$C/nuubos; T=$R/tmp/nb; CPU=$R/sys/devices/system/cpu/cpu0/cpufreq
mkdir -p $T; cp $N/busybox $T/busybox; chmod +x $T/busybox; B=$T/busybox
say() { echo "$($B cut -d' ' -f1 /proc/uptime) $*" >> $T/log; [ ! -c $R/dev/ttyS0 ] || echo "NBSTART $*" > $R/dev/ttyS0; }
stock() { say "$*: stock system"; $B cp $T/log $N/start.log; $B sync; exit 0; }
say start
# MENU: pad 12, bit 0 low = pressed. Read from the chip's register: the key
# driver of the stock system holds the pad, sysfs refuses it.
m=$($B devmem 0x1f207830 8); say "menu pad ${m:-not read}"
[ ! "$m" ] || [ $((m & 1)) = 1 ] || stock "MENU held"
# The console by its screen, in U-Boot's environment.
$B dd if=$R/dev/mtdblock0 of=$T/env bs=4096 skip=95 count=1 2>/dev/null
case $($B tr '\0' '\n' < $T/env | $B grep '^dispout=') in
	dispout=LCD752560) CONSOLE=miyoo-mini-flip ;;
	dispout=K101_IM2BVL) CONSOLE=miyoo-mini-plus ;;
	*) stock "unknown console" ;;
esac
. $N/slot.sh
# nuubOS removes this file once Home is up. A system on trial has its own tries.
t=$($B cat $N/tries 2>/dev/null); case $t in [0-9]) ;; *) t=0 ;; esac
[ $t -lt 2 ] || { $B rm -f $N/tries; stock "$t starts failed"; }
slot_choose
OK=
for s in $FIRST $GOOD a b; do
	case "$OK$LAST" in *$s*) continue ;; esac
	LAST=$LAST$s
	slot_kernel $s $T/zImage && $R/sbin/insmod $N/nbjump.ko image=$T/zImage cmdline="$(slot_cmdline $s)" wdt=120 2>> $T/log && { OK=$s; break; }
	say "system $s refused"
done
[ "$OK" ] || { $B dmesg | $B grep -a nbjump >> $T/log; stock "no system"; }
# Our kernel starts at the clock it finds: one that is safe at every voltage it may set.
echo 1000000 > $CPU/scaling_max_freq
[ "$OK" = "$TRY" ] || echo $((t + 1)) > $N/tries
$B sync; $B mount -o remount,ro $C 2>/dev/null
say "jump $OK"; $B reboot -f
