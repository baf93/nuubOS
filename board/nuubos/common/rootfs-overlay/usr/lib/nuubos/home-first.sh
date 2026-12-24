#!/bin/sh

# Started by nuubos-first, which has looked at everything the usual way to
# Home checks (S05nuubos-ui-first early, S50nuubos-ui early): this does their
# work in one go. Beside Home only what it waits for, the card's games and
# covers (storage-early.sh). rcS waits for Home before its scripts, and
# S03nuubos-state finds all this done.

: > /run/nuubos/booting
# Lights the display (0.3 s): Home needs it only for its first picture.
/usr/bin/nuubos-splash --kms boot >/run/nuubos/splash.log 2>&1 &
# As S50nuubos-ui start_ui(): the lock and the process a second start looks at.
mkdir /run/nuubos/labwc-start.lock
/usr/bin/nuubos-ui-launch >/run/nuubos/ui-bootstrap.log 2>&1 &
echo "$!" > /run/nuubos/ui-bootstrap.pid
. /usr/lib/nuubos/storage-early.sh
nuubos_storage_early_begin
: > /run/nuubos/ui-first
nuubos_storage_early
