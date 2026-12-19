#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Publish a release made by tools/ota/make-update.sh on every download host
# of its signed sources= list: SourceForge (tools/ota/publish-sf.sh) and
# GitHub (tools/ota/publish.sh). Each host is published on its own: one that
# fails (SourceForge's upload server closed every SSH connection from
# 2026-12-18) does not stop the other, and the consoles find the release on
# whichever host has it. Run it again for a host that failed; both scripts
# skip or replace what is already there.
#
#   NUUBOS_SF_USER=<sourceforge user> tools/ota/publish-all.sh OUTDIR
#
# NUUBOS_PUBLISH_HOSTS="sf github" (default both) picks the hosts.

OUT="${1:-}"
DIR="$(cd "$(dirname "$0")" && pwd)"
[ -f "$OUT/release.env" ] || { echo "Usage: NUUBOS_SF_USER=<user> $0 OUTDIR (made by tools/ota/make-update.sh)" >&2; exit 2; }
FAILED=""
for host in ${NUUBOS_PUBLISH_HOSTS:-sf github}; do
    case "$host" in
        sf) echo "=== SourceForge"; "$DIR/publish-sf.sh" "$OUT" || FAILED="$FAILED SourceForge" ;;
        github) echo "=== GitHub"; "$DIR/publish.sh" "$OUT" || FAILED="$FAILED GitHub" ;;
        *) echo "[FAIL] unknown host $host (sf, github)" >&2; FAILED="$FAILED $host" ;;
    esac
done
if [ -n "$FAILED" ]; then
    echo "[FAIL] not published on:$FAILED (run again with NUUBOS_PUBLISH_HOSTS for those)" >&2
    exit 1
fi
echo "[PASS] published on every host"
