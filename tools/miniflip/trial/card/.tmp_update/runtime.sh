#!/bin/sh
# Trial start of nuubOS from the stock system: nothing is written to the internal flash; card out = Miyoo again.
C=/mnt/SDCARD; D=$C/.tmp_update; T=/tmp/nb
mkdir -p $T; cp $D/busybox $T/busybox; chmod +x $T/busybox; B=$T/busybox
say() { echo "$($B cut -d' ' -f1 /proc/uptime) $*" >> $C/nuubos/trial.log; [ -c /dev/ttyS0 ] && echo "NBTRIAL $*" > /dev/ttyS0; }
# one try each time: stock runs this again and again while the folder is there, so it goes away first
$B rm -rf $C/nuubos/tmp_update; $B mv $D $C/nuubos/tmp_update; $B sync
[ -d $D ] && $B rm -rf $D
say "start"
cp $C/nuubos/nbjump.ko $T/
if ! /sbin/insmod $T/nbjump.ko image=$C/nuubos/zImage cmdline="$($B cat $C/nuubos/cmdline)" wdt=120 2>> $C/nuubos/trial.log; then
	$B dmesg | $B grep -a nbjump >> $C/nuubos/trial.log; say "module refused: stock"; $B sync; exit 0
fi
$B dmesg | $B grep -a nbjump >> $C/nuubos/trial.log
# our kernel starts at the clock it finds: one that is safe at every voltage it may set
echo 1000000 > /sys/devices/system/cpu/cpu0/cpufreq/scaling_max_freq
say "jump at $($B cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq)"; $B sync; $B mount -o remount,ro $C 2>/dev/null; $B sleep 1
$B reboot -f
