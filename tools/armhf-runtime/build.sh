#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# The downloadable 32-bit runtime for armhf PortMaster ports (1.1 "Beacon",
# from PR #57 by buffgwen; docs/dev/ports-armhf.md). Run in the development
# container as root (apt), from the repository root:
#
#   docker run --rm -v "$PWD:/workspace" -w /workspace nuubos-dev:0.5 \
#       tools/armhf-runtime/build.sh lock|build
#
# lock   resolve the Ubuntu noble armhf packages (PACKAGES below) with apt and
#        write tools/armhf-runtime/packages.lock: every binary .deb that
#        holds a file of files.txt, and its source package, with URL and
#        SHA-256. Run once per runtime version, then commit the lock.
# build  download exactly the lock (cached in dl/armhf-runtime/, checked by
#        SHA-256), extract the files of files.txt, add the armhf build of
#        the GL shim (cross compiler installed in this throw-away container
#        only), and write output/armhf-runtime/:
#          nuubos-armhf-runtime-$RUNTIME_VERSION.squashfs  (+ .sha256)
#          sources/<package>-<version>/  the Ubuntu source packages (GPL/LGPL)
# The image only knows the runtime's file name and SHA-256
# (package/nuubos/nuubos-ports, ARMHF_RUNTIME_*); tools/armhf-runtime/publish.sh
# puts the files on SourceForge.
set -euo pipefail
RUNTIME_VERSION=1
HERE="$(cd "$(dirname "$0")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
LOCK="$HERE/packages.lock"
FILES="$HERE/files.txt"
CACHE="$REPO/dl/armhf-runtime"
OUT="$REPO/output/armhf-runtime"
OWNER="$(stat -c %u:%g "$REPO")"
BIN_MIRROR="http://ports.ubuntu.com/ubuntu-ports"
SRC_MIRROR="http://archive.ubuntu.com/ubuntu"
# What the closure in files.txt comes from (PR #57 NOTICE).
PACKAGES="libc6 libgcc-s1 libstdc++6 zlib1g libsdl2-2.0-0 mesa-libgallium
libegl-mesa0 libegl1 libglvnd0 libgles2 libgbm1 libllvm20 libdrm2 libgl1-mesa-dri
libpulse0"

die() { echo "armhf-runtime: $*" >&2; exit 1; }
[ "$(id -u)" = 0 ] || die "run as root in the development container"

apt_setup() {
    dpkg --add-architecture armhf
    # The amd64 sources keep amd64; armhf comes from ports.ubuntu.com.
    for f in /etc/apt/sources.list.d/ubuntu.sources; do
        [ -f "$f" ] && sed -i '/^Types:/a Architectures: amd64' "$f"
    done
    cat > /etc/apt/sources.list.d/armhf.sources <<EOF
Types: deb
URIs: $BIN_MIRROR
Suites: noble noble-updates noble-security
Components: main universe
Architectures: armhf

Types: deb-src
URIs: $SRC_MIRROR
Suites: noble noble-updates noble-security
Components: main universe
EOF
    apt-get update -qq
    command -v curl >/dev/null || apt-get install -y -qq curl >/dev/null
}

files_list() { sed -n 's/^[fl] \([^ ]*\).*/\1/p' "$FILES"; }

cmd_lock() {
    apt_setup
    local w; w="$(mktemp -d)"
    # shellcheck disable=SC2086
    apt-get install -y -qq --download-only --no-install-recommends \
        -o Dir::Cache::archives="$w" $(printf '%s:armhf ' $PACKAGES) >/dev/null
    mkdir -p "$w/x"
    local need; need="$(files_list)"
    {
        echo "# tools/armhf-runtime/packages.lock: written by build.sh lock ($(date -u +%F))."
        echo "# bin|package|version|source|source-version|url|sha256"
        echo "# src|source|version|file|url|sha256"
        for deb in "$w"/*.deb; do
            rm -rf "$w/x"/*; dpkg-deb -x "$deb" "$w/x"
            # Keep only packages that hold a file of the runtime.
            hit=0; while read -r p; do [ -e "$w/x/$p" ] || [ -L "$w/x/$p" ] && { hit=1; break; }; done <<<"$need"
            [ $hit = 1 ] || continue
            pkg="$(dpkg-deb -f "$deb" Package)"; ver="$(dpkg-deb -f "$deb" Version)"
            src="$(dpkg-deb -f "$deb" Source)"; src="${src:-$pkg}"
            sver="$ver"; case "$src" in *"("*) sver="${src#*(}"; sver="${sver%)*}"; src="${src%% *}" ;; esac
            url="$(apt-get download --print-uris "$pkg:armhf=$ver" | awk -F"'" '{print $2}')"
            echo "bin|$pkg|$ver|$src|$sver|$url|$(sha256sum "$deb" | cut -d' ' -f1)"
        done
    } > "$LOCK.tmp"
    # Source packages of every binary above (once each).
    grep '^bin|' "$LOCK.tmp" | cut -d'|' -f4,5 | sort -u | while IFS='|' read -r src sver; do
        apt-get source -qq --print-uris "$src=$sver" | awk -F"'" '/^\x27/ {print $2" "$0}' |
        while read -r url rest; do
            # apt prints names URL-encoded (%2b, %7e): the real name, as
            # SourceForge refuses "%" in file names.
            file="${url##*/}"; file="$(printf '%b' "${file//%/\\x}")"; sha="$(sed -n 's/.*SHA256:\([0-9a-f]*\).*/\1/p' <<<"$rest")"
            [ -n "$sha" ] || { curl -fsSL -o "$w/$file" "$url"; sha="$(sha256sum "$w/$file" | cut -d' ' -f1)"; }
            echo "src|$src|$sver|$file|$url|$sha"
        done
    done >> "$LOCK.tmp"
    mv "$LOCK.tmp" "$LOCK"; chown "$OWNER" "$LOCK"
    echo "lock: $(grep -c '^bin|' "$LOCK") binary, $(grep -c '^src|' "$LOCK") source files"
}

fetch() {  # fetch URL SHA256 DEST
    if [ ! -f "$3" ] || [ "$(sha256sum "$3" | cut -d' ' -f1)" != "$2" ]; then
        curl -fsSL --retry 3 -o "$3.part" "$1" || die "download failed: $1"
        mv "$3.part" "$3"
    fi
    [ "$(sha256sum "$3" | cut -d' ' -f1)" = "$2" ] || die "SHA-256 mismatch: $1"
}

cmd_build() {
    [ -s "$LOCK" ] || die "no packages.lock: run lock first"
    command -v curl >/dev/null || { apt-get update -qq; apt-get install -y -qq curl >/dev/null; }
    mkdir -p "$CACHE" "$OUT"
    local w; w="$(mktemp -d)"; mkdir -p "$w/x" "$w/root"
    while IFS='|' read -r kind pkg ver src sver url sha; do
        [ "$kind" = bin ] || continue
        fetch "$url" "$sha" "$CACHE/${url##*/}"
        dpkg-deb -x "$CACHE/${url##*/}" "$w/x"
    done < "$LOCK"
    # Exactly the listed files and symlinks, nothing else.
    while read -r kind path arrow target; do
        case "$kind" in
            f) [ -f "$w/x/$path" ] || die "missing in the packages: $path"
               install -D -m 0644 "$w/x/$path" "$w/root/$path" ;;
            l) mkdir -p "$w/root/$(dirname "$path")"; ln -sfn "$target" "$w/root/$path" ;;
        esac
    done < <(grep '^[fl] ' "$FILES")
    chmod 0755 "$w/root/usr/lib/arm-linux-gnueabihf/ld-linux-armhf.so.3"
    # The armhf GL shim (spec v2.1 flags), compiled here only.
    command -v arm-linux-gnueabihf-gcc >/dev/null || apt-get install -y -qq gcc-arm-linux-gnueabihf >/dev/null
    arm-linux-gnueabihf-gcc -march=armv7-a -mfpu=neon-vfpv4 -mfloat-abi=hard -shared -fPIC \
        -std=c11 -D_GNU_SOURCE -O2 -Wall -Wextra -Wno-unused-parameter -fvisibility=hidden \
        "$REPO/package/nuubos/gl-nuubos-shim/src/nuubos_gl_shim.c" \
        -o "$w/root/usr/lib/arm-linux-gnueabihf/libgl_nuubos_shim.so" -ldl -lpthread -lm
    ln -sfn libgl_nuubos_shim.so "$w/root/usr/lib/arm-linux-gnueabihf/libGL.so.1"
    # The licence texts of what is inside (Ubuntu copyright files + the shim's).
    mkdir -p "$w/root/usr/share/doc"
    for d in "$w/x/usr/share/doc"/*/; do
        [ -f "$d/copyright" ] && install -D -m 0644 "$d/copyright" "$w/root/usr/share/doc/$(basename "$d")/copyright"
    done
    install -D -m 0644 "$REPO/package/nuubos/gl-nuubos-shim/src/LICENSE" "$w/root/usr/share/doc/libgl-nuubos-shim/copyright"
    # gzip: the nuubOS kernel reads zlib squashfs only (CONFIG_SQUASHFS_ZLIB,
    # as PortMaster's own runtimes); xz fails to mount with EINVAL.
    sq="$OUT/nuubos-armhf-runtime-$RUNTIME_VERSION.squashfs"
    rm -f "$sq"
    "$REPO/output/h700/host/bin/mksquashfs" "$w/root" "$sq" -comp gzip -Xcompression-level 9 -all-root -no-xattrs \
        -mkfs-time 0 -all-time 0 -quiet >/dev/null
    (cd "$OUT" && sha256sum "$(basename "$sq")" > "$(basename "$sq").sha256")
    # Corresponding sources (GPL/LGPL): the Ubuntu source packages.
    while IFS='|' read -r kind src sver file url sha; do
        [ "$kind" = src ] || continue
        # No Debian epoch ("1:2.66") in the folder name: SourceForge
        # refuses ":" in paths.
        file="$(printf '%b' "${file//%/\\x}")"  # locks written before the decode
        mkdir -p "$OUT/sources/$src-${sver#*:}"
        fetch "$url" "$sha" "$OUT/sources/$src-${sver#*:}/$file"
    done < "$LOCK"
    chown -R "$OWNER" "$OUT" "$CACHE"
    echo "built $(basename "$sq"): $(du -h "$sq" | cut -f1), $(cut -d' ' -f1 "$sq.sha256")"
}

case "${1:-}" in
    lock) cmd_lock ;;
    build) cmd_build ;;
    *) echo "usage: $0 lock|build" >&2; exit 2 ;;
esac
