#!/bin/sh
# One test boot of the minimal stack: first line of inittab. Puts the normal
# inittab back before anything else, so the next restart is a normal one.
# The process must be called nuubui-home, or the shutdown does not stop it and
# USERDATA stays busy. It is kept compressed and unpacked to RAM (the card
# reads ~33 MB/s, and /dev is the only tmpfs this early).
mount -t proc proc /proc; mount -o remount,rw /
cp -p /etc/inittab.pre-floor /etc/inittab
m() { read -r u _ < /proc/uptime; echo "early: $u $*" > /dev/kmsg; }
m start
mkdir -p /dev/pts /dev/shm; mount -a; mkdir -p /run/nuubos/user
# The still splash (wordmark and motto): stays until Home is complete.
/usr/bin/nuubos-splash --kms boot; m splash
mkfifo -m 600 /run/nuubos/ui-control # labwc's session makes it in the product
echo performance > /sys/devices/system/cpu/cpufreq/policy0/scaling_governor
m mounts
. /etc/early.conf
mount --bind /root/stub /usr/bin/nuubos-ui-launch
mount --bind /root/stub /usr/bin/nuubos-splash
D="$(. /usr/lib/nuubos/partitions.sh; nuubos_partition "$NUUBOS_PART_STATE")"
e2fsck -p "$D" >/dev/null 2>&1; m fsck
mount -t ext4 -o rw,noatime "$D" /state; m state
[ -n "$ACTIVE" ] && echo "$ACTIVE" > /run/nuubos/user/active
# The UI waits for random numbers (hash maps): the saved seed first.
/etc/init.d/S01seedrng start >/dev/null 2>&1
# After the picture, not beside it: both read the card.
[ -f /root/home.zst ] && zstd -qdc /root/home.zst > /dev/nuubui-home && chmod +x /dev/nuubui-home && BIN=/dev/nuubui-home
m unpacked
LD_LIBRARY_PATH=/root/kms NUUBOS_UI_OUTPUT=kms NUUBOS_UI_STATS=1 NUUBOS_UI_TRACE=1 NUUBOS_UI_WARM=/state/cache/ui-warm setsid $BIN >/run/nuubos/kms.txt 2>&1 </dev/null &
m home launched
. /usr/lib/nuubos/partitions.sh
mkdir -p /userdata; mount -t exfat -o rw,noatime,fmask=0022,dmask=0022,iocharset=utf8,errors=remount-ro "$(nuubos_partition "$NUUBOS_PART_USERDATA")" /userdata
m userdata
if [ -n "$SHOTS" ]; then
	(for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18; do
		sleep 0.4; read -r u _ < /proc/uptime; /root/shot > /run/nuubos/s-$u.raw 2>/dev/null; done) </dev/null >/dev/null 2>&1 &
fi
[ -n "$HOLD" ] && sleep "$HOLD"
# The product's governor once Home is up.
(sleep 5; echo schedutil > /sys/devices/system/cpu/cpufreq/policy0/scaling_governor) </dev/null >/dev/null 2>&1 &
# As labwc's autostart; it ends if the socket is not there yet.
(sleep 6; XDG_RUNTIME_DIR=/run/nuubos/wayland-runtime WAYLAND_DISPLAY=wayland-0 exec /usr/bin/nuubos-nightlight) </dev/null >/dev/null 2>&1 &
m go on
