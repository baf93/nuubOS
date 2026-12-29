#!/bin/sh
# try.sh good|bad : installs that update as the Home's job does; log in /state/try.log
cp /ota/updatectl /usr/bin/nuubos-updatectl
mkdir -p /userdata/.nuubos-update; mount --bind /ota/$1 /userdata/.nuubos-update
{ cut -d' ' -f1 /proc/uptime; NUUBOS_JOB_ID=1 /usr/sbin/nuubos-update-apply install; echo "rc=$?"; cut -d' ' -f1 /proc/uptime; } > /state/try.log 2>&1
umount /userdata/.nuubos-update
