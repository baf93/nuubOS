#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Locks Xwayland for X11-only PortMaster ports (package/nuubos/nuubos-ports-
# compat, docs/dev/emulation.md "PortMaster catalogue survey"). portsd runs
# it rootful and full screen on the port's Wayland session (Xwayland >= 23.1),
# so nothing of the compositor changes and Buildroot's X.Org stack (which
# would turn X11 on in Mesa, mpv, PipeWire... at their next rebuild) stays
# off. Ubuntu noble arm64: Xwayland 23.2 and xkbcomp, plus the closure of
# their DT_NEEDED that the system lacks. Run like lock.sh:
#
#   docker run --rm -v "$PWD:/workspace" -w /workspace \
#       -v "$PWD/.cache/nuubos/ports-compat-apt/lists-noble:/var/lib/apt/lists" \
#       nuubos-dev:0.5 tools/ports-compat/lock-xwayland.sh
#
# Writes package/nuubos/nuubos-ports-compat/xwayland-files.txt (f/l/b lines:
# file, symlink, program), xwayland-debs.mk and xwayland.hash; Buildroot
# reads one .hash per package, so nuubos-ports-compat.hash is compat.hash
# (lock.sh) + xwayland.hash, rewritten by either script.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
PKG="$REPO/package/nuubos/nuubos-ports-compat"
TARGET="$REPO/output/h700/target"
OWNER="$(stat -c %u:%g "$REPO")"
die() { echo "xwayland-lock: $*" >&2; exit 1; }
[ "$(id -u)" = 0 ] || die "run as root in the development container"
[ -d "$TARGET/usr/lib" ] || die "no $TARGET: build first"

dpkg --add-architecture arm64
for f in /etc/apt/sources.list.d/ubuntu.sources; do
    [ -f "$f" ] && sed -i '/^Types:/a Architectures: amd64' "$f"
done
cat > /etc/apt/sources.list.d/arm64-noble.sources <<EOF
Types: deb
URIs: http://ports.ubuntu.com/ubuntu-ports
Suites: noble noble-updates noble-security
Components: main universe
Architectures: arm64

Types: deb-src
URIs: http://archive.ubuntu.com/ubuntu
Suites: noble noble-updates noble-security
Components: main universe
EOF
apt-get update -qq
command -v curl >/dev/null || apt-get install -y -qq curl >/dev/null

w="$(mktemp -d)"; mkdir -p "$w/debs" "$w/x"; chmod 0777 "$w/debs"
python3 -I - "$w" "$TARGET" > "$w/files" <<'PY'
import os, subprocess, sys
w, target = sys.argv[1:]
x = os.path.join(w, "x")
DIRS = ["usr/lib/aarch64-linux-gnu", "lib/aarch64-linux-gnu"]
def sh(*a, **k):
    return subprocess.run(a, capture_output=True, text=True, **k).stdout
def fetch(pkg):
    # A virtual name (libtirpc3 -> libtirpc3t64 in noble) cannot be downloaded.
    if subprocess.run(["apt-get", "download", "-qq", f"{pkg}:arm64"], cwd=os.path.join(w, "debs"),
                      stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode != 0:
        return False
    for deb in os.listdir(os.path.join(w, "debs")):
        if deb.startswith(pkg + "_"):
            subprocess.run(["dpkg-deb", "-x", os.path.join(w, "debs", deb), x], check=True)
    return True
def needed(p):
    out = sh("readelf", "-d", p)
    return [l.split("[")[1].split("]")[0] for l in out.splitlines() if "(NEEDED)" in l]
def find(so):
    for d in DIRS:
        p = os.path.join(x, d, so)
        if os.path.lexists(p):
            return p
system = set()
for d in ("lib", "usr/lib"):
    for n in os.listdir(os.path.join(target, d)):
        if ".so" in n:
            system.add(n)
for pkg in ("xwayland", "x11-xkb-utils"):
    if not fetch(pkg):
        sys.exit(f"cannot download {pkg}")
# Ubuntu links Xwayland with -z now, so every GL symbol of its indirect GLX
# must resolve at start: the system libGL.so.1 is the ports' GL shim (no
# GLX), so Xwayland gets glvnd's own in its folder. Without a GLX vendor it
# answers "no GLX" and draws in software; Xwayland only uses it then.
FORCE = {"libGL.so.1"}
NAMES = {"libGLdispatch.so.0": "libglvnd0"}
progs = [("Xwayland", "usr/bin/Xwayland"), ("xkbcomp", "usr/bin/xkbcomp")]
todo = []
for name, rel in progs:
    print(f"b {rel} {name}")
    todo += needed(os.path.join(x, rel))
take, seen = [], set()
while todo:
    so = todo.pop()
    if so in seen or (so in system and so not in FORCE):
        continue
    seen.add(so)
    p = find(so)
    if not p:
        # The deb providing it: Ubuntu names libraries after the soname
        # (libxfont2, libxcvt0, libtirpc3t64...): apt-file is not needed,
        # dpkg's Provides are not reliable; try the usual name forms.
        base = so.split(".so")[0].lower().replace("_", "-")
        ver = so.split(".so.")[1].split(".")[0] if ".so." in so else ""
        for cand in ((NAMES[so],) if so in NAMES else ()) + (base + ver, base + "-" + ver, base + ver + "t64", base + "-" + ver + "t64", base):
            if fetch(cand):
                p = find(so)
                if p:
                    break
    if not p:
        sys.exit(f"no package found for {so}")
    real = os.path.realpath(p)
    take.append((so, os.path.basename(real), os.path.relpath(real, x)))
    todo += needed(real)
for so, real, rel in sorted(take):
    print(f"f {rel} {real}")
    if so != real:
        print(f"l {so} -> {real}")
PY
{
    echo "# Generated by tools/ports-compat/lock-xwayland.sh ($(date -u +%F)): do not edit."
    echo "NUUBOS_PORTS_COMPAT_XW_DEBS ="
    echo "NUUBOS_PORTS_COMPAT_XW_SRCS ="
} > "$w/debs.mk"
: > "$w/hash"; : > "$w/sources"; : > "$w/lic"
for d in "$w/debs"/*.deb; do
    hit=0
    while read -r kind rel _; do
        case "$kind" in f|b) ;; *) continue ;; esac
        dpkg-deb -c "$d" | awk '{print $NF}' | sed 's#^\./##' | grep -qxF "$rel" && { hit=1; break; }
    done < "$w/files"
    [ $hit = 1 ] || continue
    file="$(basename "$d" | sed 's/_[0-9]*%3a/_/')"
    echo "NUUBOS_PORTS_COMPAT_XW_DEBS += $file" >> "$w/debs.mk"
    echo "sha256  $(sha256sum "$d" | cut -d' ' -f1)  $file" >> "$w/hash"
    pkg="$(dpkg-deb -f "$d" Package)"; ver="$(dpkg-deb -f "$d" Version)"
    src="$(dpkg-deb -f "$d" Source)"; src="${src:-$pkg}"; sver="$ver"
    case "$src" in *"("*) sver="${src#*(}"; sver="${sver%)*}"; src="${src%% *}" ;; esac
    echo "$src=$sver" >> "$w/sources"
    lic="usr/share/doc/$pkg/copyright"
    [ -f "$w/x/$lic" ] || die "$pkg has no $lic"
    echo "sha256  $(sha256sum "$w/x/$lic" | cut -d' ' -f1)  xw/$lic" >> "$w/lic"
done
cat "$w/lic" >> "$w/hash"
sort -u "$w/sources" | while read -r s; do
    apt-get source -qq --print-uris "$s" | awk -F"'" '/^\x27/ {print $2" "$0}' |
    while read -r url rest; do
        file="${url##*/}"; file="$(printf '%b' "${file//%/\\x}")"
        sha="$(sed -n 's/.*SHA256:\([0-9a-f]*\).*/\1/p' <<<"$rest")"
        [ -n "$sha" ] || { curl -fsSL -o "$w/$file" "$url" && sha="$(sha256sum "$w/$file" | cut -d' ' -f1)"; } ||
            die "no SHA-256 for $file"
        echo "NUUBOS_PORTS_COMPAT_XW_SRCS += $file" >> "$w/debs.mk"
        echo "sha256  $sha  $file" >> "$w/hash"
    done
done
{
    echo "# Xwayland for X11-only ports, from Ubuntu noble arm64 (generated by"
    echo "# tools/ports-compat/lock-xwayland.sh). b = program (path in the packages,"
    echo "# name installed), f = library, l = soname symlink."
    cat "$w/files"
} > "$PKG/xwayland-files.txt"
cp "$w/debs.mk" "$PKG/xwayland-debs.mk"; cp "$w/hash" "$PKG/xwayland.hash"
cat "$PKG/compat.hash" "$PKG/xwayland.hash" > "$PKG/nuubos-ports-compat.hash" 2>/dev/null || true
chown "$OWNER" "$PKG/xwayland-files.txt" "$PKG/xwayland-debs.mk" "$PKG/xwayland.hash" "$PKG/nuubos-ports-compat.hash"
echo "xwayland lock: $(grep -c '^f ' "$PKG/xwayland-files.txt") libraries from $(grep -c 'DEBS +=' "$PKG/xwayland-debs.mk") packages"
du -ch $(sed -n 's/^[fb] \([^ ]*\) .*/\1/p' "$PKG/xwayland-files.txt" | sed "s#^#$w/x/#") | tail -n 1
