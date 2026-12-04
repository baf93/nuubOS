#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Publish the 32-bit runtime made by tools/armhf-runtime/build.sh build on
# SourceForge (docs/dev/ports-armhf.md), where consoles download it:
#
#   NUUBOS_SF_USER=<sourceforge user> tools/armhf-runtime/publish.sh
#
#   runtime/<file>.squashfs (+ .sha256)  what nuubos-portmaster-get fetches
#   sources/<package>-<version>/         its Ubuntu source packages, next to
#                                        the image's (shared, never changed)
# The sources go up first, the runtime last. A runtime file of the same name
# already there with other content stops the script: consoles pin its
# SHA-256, so a new runtime gets a new RUNTIME_VERSION (a new name) instead.
PROJECT="${NUUBOS_SF_PROJECT:-nuubos}"
HERE="$(cd "$(dirname "$0")" && pwd)"
OUT="$HERE/../../output/armhf-runtime"
[ -n "${NUUBOS_SF_USER:-}" ] || { echo "Usage: NUUBOS_SF_USER=<user> $0" >&2; exit 2; }
command -v rsync >/dev/null || { echo "[FAIL] rsync not installed" >&2; exit 1; }
SQ="$(ls "$OUT"/nuubos-armhf-runtime-*.squashfs 2>/dev/null | tail -n1)"
[ -f "$SQ" ] && [ -f "$SQ.sha256" ] && [ -d "$OUT/sources" ] || { echo "[FAIL] run build.sh build first" >&2; exit 1; }
(cd "$OUT" && sha256sum -c "$(basename "$SQ").sha256" >/dev/null) || { echo "[FAIL] $SQ does not match its .sha256" >&2; exit 1; }
DEST="$NUUBOS_SF_USER@frs.sourceforge.net:/home/frs/project/$PROJECT"

echo "Checking what is already there..."
CHANGED="$( { rsync -rcn --existing --out-format='%n' -e ssh "$OUT/sources/" "$DEST/sources/";
              rsync -cn --existing --out-format='%n' -e ssh "$SQ" "$SQ.sha256" "$DEST/runtime/"; } 2>/dev/null | grep -v '/$')"
[ -z "$CHANGED" ] || { echo "[FAIL] already on SourceForge with other content:" >&2; echo "$CHANGED" >&2; exit 1; }
rsync -rtv --ignore-existing --partial --progress -e ssh "$OUT/sources/" "$DEST/sources/" || exit 1
rsync -tv --partial --progress -e ssh "$SQ" "$SQ.sha256" "$DEST/runtime/" || exit 1
echo "[PASS] published $(basename "$SQ"): https://downloads.sourceforge.net/project/$PROJECT/runtime/$(basename "$SQ")"
