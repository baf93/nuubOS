#!/bin/sh

# Started by nuubos-first, which has looked at everything the usual way to
# Home checks (S05nuubos-ui-first early, S50nuubos-ui early) and started the
# splash and Home: here come the scripts that look after Home (they start it if
# nuubos-first could not), and what it waits for, the card's games and covers
# (storage-early.sh). rcS waits for Home before its scripts, and
# S03nuubos-state finds all this done.

# As S50nuubos-ui start_ui(): the lock and the process a second start looks at.
mkdir /run/nuubos/labwc-start.lock
/usr/bin/nuubos-ui-launch >/run/nuubos/ui-bootstrap.log 2>&1 &
echo "$!" > /run/nuubos/ui-bootstrap.pid
. /usr/lib/nuubos/storage-early.sh
nuubos_storage_early_begin
: > /run/nuubos/ui-first
nuubos_storage_early
# Up to here one block of inodes at a time (extlinux.conf, first.c): the usual 32,
# 128 KB for each folder looked into, kept Home waiting. Now they pay off.
for F in /sys/fs/ext4/*/inode_readahead_blks; do echo 32 > "$F"; done
