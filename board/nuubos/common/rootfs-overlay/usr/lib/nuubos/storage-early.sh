#!/bin/sh

# USERDATA mounted early, beside S03nuubos-state (its home_first): the two
# scripts whose turn it is run there once, in order, and their own calls by
# rcS take the result. Only that first call: a later start or restart works.

NUUBOS_EARLY=/run/nuubos/storage-early
NUUBOS_INITD="${NUUBOS_INITD:-/etc/init.d}"

# From here on their own calls wait for nuubos_storage_early.
nuubos_storage_early_begin()
{
    mkdir -p "$NUUBOS_EARLY"
    : > "$NUUBOS_EARLY/S04nuubos-userdata"
    : > "$NUUBOS_EARLY/S05nuubos-storage"
}

nuubos_storage_early()
{
    for NUUBOS_S in S04nuubos-userdata S05nuubos-storage; do
        NUUBOS_EARLY_RUN=1 "$NUUBOS_INITD/$NUUBOS_S" start
        echo "$?" > "$NUUBOS_EARLY/$NUUBOS_S.rc"
    done
}

# exit status 100: not started early, the caller does its work.
nuubos_storage_early_result()
{
    [ -z "$NUUBOS_EARLY_RUN" ] && [ -e "$NUUBOS_EARLY/$1" ] || return 100
    while [ ! -s "$NUUBOS_EARLY/$1.rc" ]; do sleep 0.02; done
    NUUBOS_RC="$(cat "$NUUBOS_EARLY/$1.rc")"
    rm -f "$NUUBOS_EARLY/$1" "$NUUBOS_EARLY/$1.rc"
    return "$NUUBOS_RC"
}
