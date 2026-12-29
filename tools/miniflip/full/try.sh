#!/bin/sh
# try.sh good|bad : puts that update on the card and installs it; log in /userdata/try.log
cp /ota/updatectl /usr/bin/nuubos-updatectl
mkdir -p /userdata/.nuubos-update
cp /ota/$1/* /userdata/.nuubos-update/
sync
{ date; NUUBOS_JOB_ID=1 /usr/sbin/nuubos-update-apply install; echo "rc=$?"; date; } > /userdata/try.log 2>&1
