#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Locks the 64-bit compatibility libraries for PortMaster ports
# (package/nuubos/nuubos-ports-compat, docs/dev/emulation.md "PortMaster
# catalogue survey"). Many aarch64 ports are built on Ubuntu and need
# libraries nuubOS does not ship, or ships with another soname
# (libpulse-simple.so.0, libFLAC.so.8, libxml2.so.2...). Run in the
# development container as root, from the repository root, after a build
# (it reads output/h700/target to know what the system already has):
#
#   docker run --rm -v "$PWD:/workspace" -w /workspace \
#       -v "$PWD/.cache/nuubos/ports-compat-apt/lists:/var/lib/apt/lists" \
#       nuubos-dev:0.5 tools/ports-compat/lock.sh
# (the cache keeps apt's indexes, Contents included, between runs)
#
# Reads tools/ports-compat/sonames.txt (the sonames ports asked for), finds
# the Ubuntu jammy arm64 packages (focal for sonames jammy no longer has) providing them, takes each soname and the
# closure of its DT_NEEDED that the system lacks, and writes
#   package/nuubos/nuubos-ports-compat/files.txt   f/l lines (file, symlink)
#   package/nuubos/nuubos-ports-compat/debs.mk     binary + source URLs
#   package/nuubos/nuubos-ports-compat/nuubos-ports-compat.hash
# URLs are Launchpad's (+files/), which keep every published file.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
PKG="$REPO/package/nuubos/nuubos-ports-compat"
TARGET="$REPO/output/h700/target"
OWNER="$(stat -c %u:%g "$REPO")"
LP="https://launchpad.net/ubuntu/+archive/primary/+files"
die() { echo "ports-compat: $*" >&2; exit 1; }
[ "$(id -u)" = 0 ] || die "run as root in the development container"
[ -d "$TARGET/usr/lib" ] || die "no $TARGET: build first"

# apt-file first: from then on apt-get update fetches the Contents indexes.
command -v apt-file >/dev/null || { apt-get update -qq; apt-get install -y -qq apt-file >/dev/null; }
dpkg --add-architecture arm64
for f in /etc/apt/sources.list.d/ubuntu.sources; do
    [ -f "$f" ] && sed -i '/^Types:/a Architectures: amd64' "$f"
done
cat > /etc/apt/sources.list.d/arm64-jammy.sources <<EOF
Types: deb
URIs: http://ports.ubuntu.com/ubuntu-ports
Suites: jammy jammy-updates jammy-security focal focal-updates focal-security
Components: main universe
Architectures: arm64

Types: deb-src
URIs: http://archive.ubuntu.com/ubuntu
Suites: jammy jammy-updates jammy-security focal focal-updates focal-security
Components: main universe
EOF
cat > /etc/apt/preferences.d/jammy-arm64 <<EOF
Package: *:arm64
Pin: release n=jammy-security
Pin-Priority: 990

Package: *:arm64
Pin: release n=jammy-updates
Pin-Priority: 990

Package: *:arm64
Pin: release n=jammy
Pin-Priority: 980

Package: *:arm64
Pin: release n=focal-security
Pin-Priority: 600

Package: *:arm64
Pin: release n=focal-updates
Pin-Priority: 600
EOF
apt-get update -qq
command -v curl >/dev/null || apt-get install -y -qq curl >/dev/null

w="$(mktemp -d)"; mkdir -p "$w/debs" "$w/x"; chmod 0777 "$w/debs"  # apt downloads as _apt
# Closure without apt's resolver (jammy arm64 next to the container's noble
# amd64 cannot be co-installed): each requested soname and each DT_NEEDED
# the system lacks is looked up with apt-file, its package downloaded alone
# (apt-get download, pinned jammy-updates/security) and extracted.
# apt-file takes about a minute per soname: what it found is kept in
# .cache (soname package lines, also seedable from an old lock log).
CACHE="$REPO/.cache/nuubos/ports-compat-apt/sonames.cache"
mkdir -p "$(dirname "$CACHE")"; touch "$CACHE"
python3 -I - "$w" "$TARGET" "$HERE/sonames.txt" "$CACHE" > "$w/files" <<'PY'
import os, re, subprocess, sys
w, target, req, cache_path = sys.argv[1:]
cache = dict(l.split()[:2] for l in open(cache_path) if len(l.split()) >= 2)
x = os.path.join(w, "x")
# libpulse keeps its private libpulsecommon in a subfolder (RUNPATH).
DIRS = ["usr/lib/aarch64-linux-gnu", "lib/aarch64-linux-gnu", "usr/lib/aarch64-linux-gnu/pulseaudio"]
def needed(path):
    out = subprocess.run(["readelf", "-d", path], capture_output=True, text=True).stdout
    return [l.split("[")[1].split("]")[0] for l in out.splitlines() if "(NEEDED)" in l]
def find(so):
    for d in DIRS:
        p = os.path.join(x, d, so)
        if os.path.exists(p):
            return p
def fetch(so):
    if so in cache:
        return get(so, cache[so])
    out = subprocess.run(["apt-file", "-a", "arm64", "search", "-x", "lib/aarch64-linux-gnu/(pulseaudio/)?" + re.escape(so) + "$"],
                         capture_output=True, text=True).stdout
    pkgs = sorted({l.split(":")[0] for l in out.splitlines() if l},
                  key=lambda p: (p.endswith(("-dbg", "-dev")), "-extra" in p, p))
    if not pkgs:
        print(f"SKIP {so}: no jammy/focal arm64 package has it", file=sys.stderr)
        return False
    with open(cache_path, "a") as c:
        c.write(f"{so} {pkgs[0]}\n")
    return get(so, pkgs[0])
def get(so, pkg):
    subprocess.run(["apt-get", "download", "-qq", f"{pkg}:arm64"], cwd=os.path.join(w, "debs"), check=True,
                   stdout=subprocess.DEVNULL)
    for deb in os.listdir(os.path.join(w, "debs")):
        if deb.startswith(pkg + "_"):
            subprocess.run(["dpkg-deb", "-x", os.path.join(w, "debs", deb), x], check=True)
    print(f"{so}: {pkg}", file=sys.stderr)
    return True
system = set()
for d in ("lib", "usr/lib"):
    for n in os.listdir(os.path.join(target, d)):
        if ".so" in n:
            system.add(n)
todo = [l.strip() for l in open(req) if l.strip() and not l.startswith("#")]
take, seen = [], set()
while todo:
    so = todo.pop()
    if so in seen or so in system:
        continue
    seen.add(so)
    p = find(so)
    if not p and fetch(so):
        p = find(so)
    if not p:
        # A requested soname no release has, or a dependency of one: the
        # libraries needing it stay (they may load what they need with
        # dlopen, or the port bundles it); reported for the docs.
        print(f"SKIP {so}: not found", file=sys.stderr)
        continue
    real = os.path.realpath(p)
    take.append((so, os.path.basename(real), os.path.relpath(real, x)))
    todo += needed(real)
for so, real, rel in sorted(take):
    print(f"f {rel} {real}")
    if so != real:
        print(f"l {so} -> {real}")
PY
# Packages holding a taken file, and their sources.
{
    echo "# Generated by tools/ports-compat/lock.sh ($(date -u +%F)): do not edit."
    echo "NUUBOS_PORTS_COMPAT_DEBS ="
    echo "NUUBOS_PORTS_COMPAT_SRCS ="
} > "$w/debs.mk"
echo "# Generated by tools/ports-compat/lock.sh: locally computed (apt-verified downloads)" > "$w/hash"
for d in "$w/debs"/*.deb; do
    hit=0
    while read -r kind rel _; do
        [ "$kind" = f ] || continue
        dpkg-deb -c "$d" | awk '{print $NF}' | sed 's#^\./##' | grep -qxF "$rel" && { hit=1; break; }
    done < "$w/files"
    [ $hit = 1 ] || continue
    # The archive's name has no epoch (apt saves "1%3a0.8.9" locally).
    file="$(basename "$d" | sed 's/_[0-9]*%3a/_/')"
    echo "NUUBOS_PORTS_COMPAT_DEBS += $file" >> "$w/debs.mk"
    echo "sha256  $(sha256sum "$d" | cut -d' ' -f1)  $file" >> "$w/hash"
    pkg="$(dpkg-deb -f "$d" Package)"; ver="$(dpkg-deb -f "$d" Version)"
    src="$(dpkg-deb -f "$d" Source)"; src="${src:-$pkg}"; sver="$ver"
    case "$src" in *"("*) sver="${src#*(}"; sver="${sver%)*}"; src="${src%% *}" ;; esac
    echo "$src=$sver" >> "$w/sources"
    # Its copyright file: NUUBOS_PORTS_COMPAT_LICENSE_FILES (legal-info).
    lic="usr/share/doc/$pkg/copyright"
    # Ubuntu links some doc folders to another package's (libgomp1 ->
    # gcc-12-base): that package comes too, for its copyright file.
    if [ ! -f "$w/x/$lic" ] && [ -L "$w/x/usr/share/doc/$pkg" ]; then
        t="$(basename "$(readlink "$w/x/usr/share/doc/$pkg")")"
        # Same version as the package linking to it: same source package.
        # (Launchpad by name: apt would take an Arch: all one from noble.)
        tv="$(dpkg-deb -f "$d" Version | sed 's/^[0-9]*://')"
        for a in all arm64; do
            curl -fsSL -o "$w/debs/${t}_${tv}_$a.deb" "$LP/${t}_${tv}_$a.deb" && break
            rm -f "$w/debs/${t}_${tv}_$a.deb"
        done
        ls "$w/debs/${t}_${tv}"_*.deb >/dev/null 2>&1 || die "cannot download $t $tv"
        for td in "$w/debs/${t}_${tv}"_*.deb; do dpkg-deb -x "$td" "$w/x"; echo "$td" >> "$w/docdebs"; done
    fi
    [ -f "$w/x/$lic" ] || die "$pkg has no $lic"
    echo "sha256  $(sha256sum "$w/x/$lic" | cut -d' ' -f1)  x/$lic" >> "$w/lic"
done
# The doc packages above: listed and in the sources too, nothing installed.
sort -u "$w/docdebs" 2>/dev/null | while read -r d; do
    file="$(basename "$d" | sed 's/_[0-9]*%3a/_/')"
    grep -qxF "NUUBOS_PORTS_COMPAT_DEBS += $file" "$w/debs.mk" && continue
    echo "NUUBOS_PORTS_COMPAT_DEBS += $file" >> "$w/debs.mk"
    echo "sha256  $(sha256sum "$d" | cut -d' ' -f1)  $file" >> "$w/hash"
    pkg="$(dpkg-deb -f "$d" Package)"; ver="$(dpkg-deb -f "$d" Version)"
    src="$(dpkg-deb -f "$d" Source)"; src="${src:-$pkg}"; sver="$ver"
    case "$src" in *"("*) sver="${src#*(}"; sver="${sver%)*}"; src="${src%% *}" ;; esac
    echo "$src=$sver" >> "$w/sources"
    echo "source $src=$sver <- $(basename "$d")" >&2
    # Its copyright file is a license file of the package too (legal-info).
    lic="usr/share/doc/$pkg/copyright"
    [ -f "$w/x/$lic" ] && echo "sha256  $(sha256sum "$w/x/$lic" | cut -d' ' -f1)  x/$lic" >> "$w/lic"
done
cat "$w/lic" >> "$w/hash"
# A source apt does not list (an Arch: all binary of another release):
# its .dsc from Launchpad, which keeps every version, gives the files.
src_uris() {
    local src="${1%%=*}" ver="${1#*=}" dsc
    if apt-get source -qq --print-uris "$1" 2>/dev/null | grep -q "^'"; then
        apt-get source -qq --print-uris "$1" | awk -F"'" '/^\x27/ {print $2" "$0}'
        return
    fi
    echo "source $1: not in apt, from Launchpad" >&2
    dsc="${src}_${ver#*:}.dsc"
    curl -fsSL -o "$w/$dsc" "$LP/$dsc" || die "no source for $1"
    echo "$LP/$dsc SHA256:$(sha256sum "$w/$dsc" | cut -d' ' -f1)"
    awk '/^Checksums-Sha256:/ {on=1; next} /^[^ ]/ {on=0} on && NF == 3 {print $3, $1}' "$w/$dsc" |
    while read -r f sha; do echo "$LP/$f SHA256:$sha"; done
}
sort -u "$w/sources" | while read -r s; do
    src_uris "$s" |
    while read -r url rest; do
        file="${url##*/}"; file="$(printf '%b' "${file//%/\\x}")"
        sha="$(sed -n 's/.*SHA256:\([0-9a-f]*\).*/\1/p' <<<"$rest")"
        [ -n "$sha" ] || { curl -fsSL -o "$w/$file" "$url" && sha="$(sha256sum "$w/$file" | cut -d' ' -f1)"; } ||
            die "no SHA-256 for $file"
        echo "NUUBOS_PORTS_COMPAT_SRCS += $file" >> "$w/debs.mk"
        echo "sha256  $sha  $file" >> "$w/hash"
    done
done
{
    echo "# Files of the ports' 64-bit compatibility libraries, from Ubuntu jammy"
    echo "# arm64 (generated by tools/ports-compat/lock.sh). f = file (path in the"
    echo "# packages, name installed), l = soname symlink."
    cat "$w/files"
} > "$PKG/files.txt"
# Buildroot reads one .hash per package: this lock's part + lock-xwayland.sh's.
cp "$w/debs.mk" "$PKG/debs.mk"; cp "$w/hash" "$PKG/compat.hash"
cat "$PKG/compat.hash" "$PKG/xwayland.hash" > "$PKG/nuubos-ports-compat.hash" 2>/dev/null ||
    cp "$PKG/compat.hash" "$PKG/nuubos-ports-compat.hash"
chown "$OWNER" "$CACHE" "$PKG/files.txt" "$PKG/debs.mk" "$PKG/compat.hash" "$PKG/nuubos-ports-compat.hash"
echo "lock: $(grep -c '^f ' "$PKG/files.txt") libraries from $(grep -c 'DEBS +=' "$PKG/debs.mk") packages, $(grep -c 'SRCS +=' "$PKG/debs.mk") source files"
du -ch $(sed -n 's/^f \([^ ]*\) .*/\1/p' "$PKG/files.txt" | sed "s#^#$w/x/#") | tail -n 1
