#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Publish a release made by tools/ota/make-update.sh on SourceForge, the
# download and OTA backend of every channel (EPIC-048, maintainer decision
# 2026-11-10).
#
#   NUUBOS_SF_USER=<sourceforge user> [NUUBOS_SF_HOLD_CHANNEL=1] [NUUBOS_SF_IMAGE_ONLY=1] tools/ota/publish-sf.sh OUTDIR
#
# Same layout as the GitHub releases, under /home/frs/project/<project>
# (NUUBOS_SF_PROJECT, default nuubos), served by downloads.sourceforge.net:
#   <tag>/                   payload, image, legal-info, SHA256SUMS, README.txt
#   channel-<channel>/       nuubos-update.manifest(.sig)
#   sources/<pkg>-<version>/ upstream source archives, shared by every release
#                            (OUTDIR/sources/ from tools/ota/add-image.sh);
#                            only new ones go up, existing ones never change
# The release files go up before the manifest that points to them. Needs
# rsync and the maintainer's SSH key added to the SourceForge account.

PROJECT="${NUUBOS_SF_PROJECT:-nuubos}"
OUT="${1:-}"
[ -f "$OUT/release.env" ] || { echo "Usage: NUUBOS_SF_USER=<user> $0 OUTDIR (made by tools/ota/make-update.sh)" >&2; exit 2; }
[ -n "${NUUBOS_SF_USER:-}" ] || { echo "[FAIL] NUUBOS_SF_USER is not set" >&2; exit 2; }
command -v rsync >/dev/null || { echo "[FAIL] rsync not installed" >&2; exit 1; }
. "$OUT/release.env"
M="$OUT/channel-$CHANNEL$SUFFIX/nuubos-update.manifest"
[ -f "$OUT/$TAG/$PAYLOAD" ] && [ -f "$M" ] && [ -f "$M.sig" ] || { echo "[FAIL] $OUT is incomplete" >&2; exit 1; }
DEST="$NUUBOS_SF_USER@frs.sourceforge.net:/home/frs/project/$PROJECT"

# The release notes, shown by SourceForge under the folder's file list.
if [ -f "$OUT/release-notes.txt" ]; then
    { echo "nuubOS $VERSION ($CHANNEL channel)"; echo; cat "$OUT/release-notes.txt"; } > "$OUT/$TAG/README.txt"
fi
if [ -d "$OUT/sources" ]; then
    # An archive already there with other content would change what older
    # releases point to: stop instead of replacing it.
    echo "Checking the shared sources..."
    CHANGED="$(rsync -rcn --existing --out-format='%n' -e ssh "$OUT/sources/" "$DEST/sources/" | grep -v '/$')"
    [ -z "$CHANGED" ] || { echo "[FAIL] shared sources differ on SourceForge:" >&2; echo "$CHANGED" >&2; exit 1; }
    echo "Uploading new shared sources..."
    rsync -rtv --ignore-existing --partial --progress -e ssh "$OUT/sources/" "$DEST/sources/" || exit 1
fi
if [ -s "$OUT/sources.sha256" ]; then
    # SOURCES.txt may point at archives published by an earlier release
    # (NUUBOS_PUBLISHED_SOURCES, tools/ota/legal-sources.py): each one must
    # really be there before the release that points to it goes up.
    echo "Checking that every listed source archive is on SourceForge..."
    LIST="$(mktemp)" || exit 1
    rsync -r --list-only -e ssh "$DEST/sources/" > "$LIST" || { rm -f "$LIST"; echo "[FAIL] cannot list sources/ on SourceForge" >&2; exit 1; }
    MISSING="$(awk 'NR == FNR { if ($1 !~ /^d/) { $1 = $2 = $3 = $4 = ""; sub(/^ +/, ""); have[$0] = 1 }; next }
                    !($2 in have) { print $2 }' "$LIST" "$OUT/sources.sha256")"
    rm -f "$LIST"
    [ -z "$MISSING" ] || { echo "[FAIL] listed in SOURCES.txt but not on SourceForge:" >&2; echo "$MISSING" >&2; exit 1; }
fi
# NUUBOS_SF_IMAGE_ONLY=1: a test build to flash, never offered as an update:
# no OTA payload (nor its line in SHA256SUMS), and the channel stays as it is.
if [ "${NUUBOS_SF_IMAGE_ONLY:-0}" = 1 ]; then
    sed -i "/ $PAYLOAD\$/d" "$OUT/$TAG/SHA256SUMS" || exit 1
    echo "Uploading $TAG (image only)..."
    rsync -rtv --partial --progress --exclude="$PAYLOAD" -e ssh "$OUT/$TAG/" "$DEST/$TAG/" || exit 1
    echo "[PASS] $TAG on SourceForge to download and flash; channel $CHANNEL NOT changed"
    exit 0
fi
echo "Uploading $TAG..."
rsync -rtv --partial --progress -e ssh "$OUT/$TAG/" "$DEST/$TAG/" || exit 1
# NUUBOS_SF_HOLD_CHANNEL=1: the release files only, the channel keeps its
# manifest (an OTA test from SourceForge with the manifest staged on a
# console first; run again without it to point the channel).
if [ "${NUUBOS_SF_HOLD_CHANNEL:-0}" = 1 ]; then
    echo "[PASS] $TAG on SourceForge; channel $CHANNEL NOT changed (NUUBOS_SF_HOLD_CHANNEL=1)"
    exit 0
fi
echo "Pointing channel $CHANNEL to $TAG..."
rsync -rtv -e ssh "$M" "$M.sig" "$DEST/channel-$CHANNEL$SUFFIX/" || exit 1
echo "[PASS] $TAG on SourceForge, channel $CHANNEL points to it"
echo "Check: curl -sL https://downloads.sourceforge.net/project/$PROJECT/channel-$CHANNEL$SUFFIX/nuubos-update.manifest | grep version"
