#!/bin/sh
# Add the flashable image and the license material to a release made by
# tools/ota/make-update.sh, so tools/ota/publish.sh uploads them with the
# OTA payload (EPIC-048, LICENSING.md, docs/dev/build-deploy.md).
#
#   tools/ota/add-image.sh OUTDIR
#
# Needs a full image build and `compile.sh legal-info` of the same build.
# Writes into OUTDIR/<tag>/:
#   nuubOS-<version>-anbernic-h700.img.xz     image for SD1
#   nuubOS-<version>-legal-info.tar           legal-info without the upstream
#                                             archives (OUTDIR/sources/)
#   nuubOS-<version>-third-party-notices.tar.gz
#   SHA256SUMS                                         every file above + payload

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="${1:-}"
[ -f "$OUT/release.env" ] || { echo "Usage: $0 OUTDIR (made by tools/ota/make-update.sh)" >&2; exit 2; }
. "$OUT/release.env"
IMAGES="$ROOT/output/h700/images"
LEGAL="$ROOT/output/h700/legal-info"
IMG="$IMAGES/nuubOS-anbernic-h700.img"
TARGET="$ROOT/output/h700/target"
[ -f "$IMG" ] || { echo "[FAIL] $IMG missing: run a full image build" >&2; exit 1; }
[ -f "$LEGAL/manifest.csv" ] || { echo "[FAIL] $LEGAL missing: run compile.sh legal-info" >&2; exit 1; }
# legal-info must describe this build.
[ "$LEGAL/manifest.csv" -nt "$IMAGES/rootfs.tar" ] || {
    echo "[FAIL] legal-info is older than the image: run compile.sh legal-info again" >&2; exit 1; }
BASE="nuubOS-$VERSION"
DIR="$OUT/$TAG"
mkdir -p "$DIR" || exit 1

echo "Compressing the image..."
xz -T0 -9 -c "$IMG" > "$DIR/$BASE-anbernic-h700.img.xz.tmp" && \
    mv "$DIR/$BASE-anbernic-h700.img.xz.tmp" "$DIR/$BASE-anbernic-h700.img.xz" || exit 1

echo "Packing legal-info..."
rm -f "$DIR/$BASE-legal-info.tar.part"* "$DIR/$BASE-legal-info.tar"
# Only the per-release part goes into the tar (licenses, manifests, patches,
# nuubOS' own sources, SOURCES.txt); the upstream archives a license asks
# for go to OUTDIR/sources/, which tools/ota/publish-sf.sh uploads once to
# the shared SourceForge folder sources/ (docs/dev/build-deploy.md
# "Legal-info"). host-sources are left out: host tools are not distributed.
# Archives an earlier release already shared are referenced, not uploaded
# again: the sources.sha256 of the release folders next to OUTDIR
# (publish-sf.sh checks each one is on SourceForge before publishing).
if [ -z "${NUUBOS_PUBLISHED_SOURCES+set}" ]; then
    NUUBOS_PUBLISHED_SOURCES=""
    for f in "$(dirname "$OUT")"/*/sources.sha256; do
        [ -f "$f" ] && [ "$(dirname "$f")" != "$OUT" ] && [ "$(cd "$(dirname "$f")" && pwd)" != "$(cd "$OUT" && pwd)" ] &&
            NUUBOS_PUBLISHED_SOURCES="$NUUBOS_PUBLISHED_SOURCES${NUUBOS_PUBLISHED_SOURCES:+:}$f"
    done
fi
export NUUBOS_PUBLISHED_SOURCES
python3 -I "$ROOT/tools/ota/legal-sources.py" "$LEGAL" "$OUT" "$TAG" || exit 1
tar -cf "$DIR/$BASE-legal-info.tar" -C "$OUT/legal-stage" legal-info \
    -C "$ROOT" LICENSE LICENSING.md licenses || exit 1

echo "Packing third-party notices..."
tar -C "$TARGET/usr/share" -czf "$DIR/$BASE-third-party-notices.tar.gz" licenses || exit 1

( cd "$DIR" && sha256sum -- * | grep -v ' SHA256SUMS$' > SHA256SUMS ) || exit 1
echo "[PASS] $DIR: image, legal-info, notices, SHA256SUMS; upstream sources in $OUT/sources"
