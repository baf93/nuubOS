#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Split Buildroot's legal-info into the per-release part and the shared
source archives (maintainer decision 2026-11-19, docs/dev/build-deploy.md
"Legal-info").

    tools/ota/legal-sources.py LEGAL OUTDIR TAG

Writes:
  OUTDIR/legal-stage/legal-info/   what goes into the release's legal-info
      tar: manifests, buildroot.config, licenses/, host-licenses/, the patches
      and series of every package, the full sources of nuubOS' own packages
      (their version numbers do not change with the code), SOURCES.txt.
  OUTDIR/sources/<pkg>-<version>/  the upstream source archives whose license
      asks for the source (copyleft, non-commercial or unclassified terms),
      hard links into LEGAL. tools/ota/publish-sf.sh uploads them once to the
      shared SourceForge folder sources/; a version already there is never
      replaced, so older releases keep pointing at their exact archives.

Left out (license texts stay in licenses/): archives under purely permissive
terms (no license asks for their source), linux-firmware (binary-only blobs,
no source exists) and linux-headers (only used to build the toolchain; none
of it is in the image). host-sources never leave the build machine: host
tools are not distributed. nuubos-ports-compat (Ubuntu packages): its binary
.deb files (the Ubuntu source packages are listed) and the source packages
whose copyright files name permissive terms only (COMPAT_PERMISSIVE).
nuubos-armhf-runtime (the 32-bit runtime squashfs in the image since
nightly 2): the squashfs is a binary; its sources are the Ubuntu source
packages of tools/armhf-runtime/packages.lock, which
tools/armhf-runtime/publish.sh put in sources/<source>-<version>/ when the
runtime was published: listed with the lock's SHA-256, never copied.

Already published archives (NUUBOS_PUBLISHED_SOURCES: colon-separated
sources.sha256 files of releases published before, tools/ota/add-image.sh
passes the sibling release folders): an archive whose <pkg>-<version>/<file>
is listed there is not copied to OUTDIR/sources (nothing to upload) and
SOURCES.txt gives the published SHA-256. Legal-info regenerates git
tarballs with other tar metadata (same files, other bytes), so the archive
built now may differ from the one already shared (1.0.0, libretro-vice).
tools/ota/publish-sf.sh checks that every listed archive is on SourceForge.
"""
import csv
import glob
import hashlib
import os
import re
import shutil
import sys

PROJECT = os.environ.get("NUUBOS_SF_PROJECT", "nuubos")
URL = f"https://downloads.sourceforge.net/project/{PROJECT}/sources"
BROWSE = f"https://sourceforge.net/projects/{PROJECT}/files/sources/"
NO_SOURCE = {"linux-firmware": "binary-only firmware, no source exists",
             "linux-headers": "build-time headers only, nothing of it is in the image"}
PATCH_NAMES = re.compile(r"(\.patch|\.diff)$|^series$")
# Ubuntu source packages of nuubos-ports-compat whose copyright files list
# permissive terms only (2026-12-12, from each deb's DEP-5 License fields;
# free-form files checked for any GPL/LGPL/MPL/Sleepycat mention). A source
# package with a single copyleft or unknown term keeps its archives, also
# when that file is only a build script (ICU, OpenSSL, lz4, libsodium...).
# Files are named <source>_<version>... (.dsc, .orig*.tar.*, .debian.tar.*).
COMPAT_PERMISSIVE = {
    "aom", "dav1d", "libbsd", "libfontenc", "libgsm", "libice", "libmd", "libmodplug",
    "librabbitmq", "libsdl2-net", "libsm", "libtheora", "libvpx", "libwebp", "libx11",
    "libxau", "libxcb", "libxcomposite", "libxcursor", "libxcvt", "libxdamage", "libxdmcp",
    "libxext", "libxfixes", "libxfont", "libxi", "libxkbfile", "libxml2", "libxmu",
    "libxpm", "libxrandr", "libxrender", "libxshmfence", "libxt", "libxxf86dga",
    "libxxf86vm", "norm", "ocl-icd", "openjpeg2", "snappy", "sndio", "speex",
    "x11-xkb-utils", "xwayland",
}
# Terms that do not ask for the source. Anything else (GPL, LGPL, MPL,
# the non-commercial core licenses, "others", unknown names) keeps it.
PERMISSIVE = {
    "mit", "mit-0", "x11", "isc", "zlib", "apache-2.0", "apache-2.0 with llvm-exception",
    "ofl-1.1", "cc0-1.0", "unlicense", "public domain", "public-domain", "bsl-1.0",
    "curl", "libpng", "libpng-2.0", "ijg", "libjpeg license", "ftl", "python-2.0", "psf-2.0",
    "sgi", "khronos", "hpnd", "openssl", "ssleay", "fsfap", "fsful", "fsfullr",
    "bzip2-1.0.6", "info-zip", "ncsa", "unicode-dfs-2016", "unicode-3.0", "0bsd", "wtfpl",
    "bitstream vera", "arev", "boost", "json", "mit-like", "bsd-like", "smlnj",
}


def permissive(license_text):
    text = re.sub(r"\([^)]*\)", "", license_text)
    tokens = [t.strip().lower() for t in re.split(r",|;|/|\bor\b|\band\b", text)]
    tokens = [t for t in tokens if t]
    if not tokens:
        return False
    for t in tokens:
        if t in PERMISSIVE or re.fullmatch(r"bsd-[0-9](-clause)?([-a-z]*)?", t) \
                or (t.startswith("cc-by-") and "-sa" not in t and "-nc" not in t):
            continue
        return False
    return True


ARMHF_LOCK = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "armhf-runtime", "packages.lock")


def armhf_sources():
    """'<sha256>  <source>-<version>/<file>' of the 32-bit runtime's sources."""
    out = []
    with open(ARMHF_LOCK) as f:
        for line in f:
            p = line.rstrip("\n").split("|")
            if len(p) == 6 and p[0] == "src":
                # Folder without the Debian epoch ("1:1.3" -> "1.3"), as
                # tools/armhf-runtime/build.sh publishes it: SourceForge
                # refuses ":" in paths.
                out.append(f"{p[5]}  {p[1]}-{p[2].split(':', 1)[-1]}/{p[3]}")
    return sorted(set(out))


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def published_sources():
    """<pkg>-<version>/<file> -> SHA-256 of the copy already on SourceForge."""
    known = {}
    for path in filter(None, os.environ.get("NUUBOS_PUBLISHED_SOURCES", "").split(":")):
        if not os.path.isfile(path):
            continue
        with open(path) as f:
            for line in f:
                m = re.match(r"([0-9a-f]{64})  (\S.*)$", line.rstrip("\n"))
                if m:
                    known.setdefault(m.group(2), m.group(1))
    return known


def compat_reason(name):
    if name.endswith(".deb"):
        return "Ubuntu binary package, its source package is listed"
    if name.split("_", 1)[0] in COMPAT_PERMISSIVE:
        return "Ubuntu source package under permissive terms only (copyright in licenses/)"
    return None


def real_file(package, path):
    """path, or the file it means when legal-info holds a dead link: a patch
    shared between two packages is a relative link in the package's folder,
    and Buildroot copies the link as it is."""
    if os.path.exists(path) or not os.path.islink(path):
        return path
    root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
    pattern = os.path.join(glob.escape(root), "package", "**", package, os.path.basename(path))
    found = [f for f in glob.glob(pattern, recursive=True) if os.path.isfile(f)]
    if len(found) != 1:
        sys.exit(f"{path}: dead link, {len(found)} files for it in package/")
    return os.path.realpath(found[0])


def link_or_copy(src, dst):
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    if os.path.exists(dst):
        os.unlink(dst)
    try:
        os.link(src, dst)
    except OSError:
        shutil.copy2(src, dst)


def main():
    if len(sys.argv) != 4:
        sys.exit("Usage: legal-sources.py LEGAL OUTDIR TAG")
    legal, out, tag = sys.argv[1:]
    stage = os.path.join(out, "legal-stage", "legal-info")
    shared = os.path.join(out, "sources")
    for d in (os.path.join(out, "legal-stage"), shared):
        shutil.rmtree(d, ignore_errors=True)
    os.makedirs(stage)
    for name in ("manifest.csv", "host-manifest.csv", "buildroot.config", "README", "legal-info.sha256"):
        if os.path.exists(os.path.join(legal, name)):
            shutil.copy2(os.path.join(legal, name), stage)
    for name in ("licenses", "host-licenses"):
        shutil.copytree(os.path.join(legal, name), os.path.join(stage, name))

    listed, omitted, own = [], [], []
    sizes = {"shared": 0, "omitted": 0, "own": 0, "reused": 0}
    published = published_sources()
    reused = 0
    with open(os.path.join(legal, "manifest.csv"), newline="") as f:
        rows = list(csv.DictReader(f))
    for row in rows:
        pkg = f"{row['PACKAGE']}-{row['VERSION']}"
        src = os.path.join(legal, "sources", pkg)
        if not os.path.isdir(src):
            continue
        local = row["SOURCE SITE"].startswith("/")
        for name in sorted(os.listdir(src)):
            path = real_file(row["PACKAGE"], os.path.join(src, name))
            size = os.path.getsize(path)
            if local or PATCH_NAMES.search(name):
                link_or_copy(path, os.path.join(stage, "sources", pkg, name))
                if local:
                    sizes["own"] += size
                    own.append(pkg)
                continue
            reason = NO_SOURCE.get(row["PACKAGE"])
            if reason is None and row["PACKAGE"] == "nuubos-armhf-runtime":
                reason = "the 32-bit runtime as built, its Ubuntu source packages are listed"
            if reason is None and row["PACKAGE"] == "nuubos-ports-compat":
                reason = compat_reason(name)
            elif reason is None and permissive(row["LICENSE"]):
                reason = f"permissive terms ({row['LICENSE']}), license text in licenses/{pkg}/"
            if reason:
                omitted.append(f"{pkg}/{name}: {reason}")
                sizes["omitted"] += size
                continue
            key = f"{pkg}/{name}"
            if key in published:
                listed.append(f"{published[key]}  {key}")
                sizes["reused"] += size
                reused += 1
                continue
            link_or_copy(path, os.path.join(shared, pkg, name))
            listed.append(f"{sha256(path)}  {key}")
            sizes["shared"] += size

    if any(r["PACKAGE"] == "nuubos-armhf-runtime" for r in rows):
        rt = armhf_sources()
        listed.extend(rt)
        reused += len(rt)

    with open(os.path.join(stage, "SOURCES.txt"), "w") as f:
        f.write(f"""nuubOS {tag}: where the source code is

The complete corresponding source code of the nuubOS image is:
- sources/<package>-<version>/ in this archive: the patches nuubOS applies
  to every package (in the order of its 'series' file, else by name) and
  the full source of nuubOS' own programs;
- the upstream source archives below, kept on the nuubOS SourceForge
  project, in the shared folder {BROWSE}
  (one folder per package version, also used by other nuubOS releases;
  kept as long as any release that uses them is offered). Download one with
  {URL}/<package>-<version>/<file>
  and check it against the SHA-256 listed here;
- the build configuration: buildroot.config and the nuubOS repository at
  the tag {tag} (https://github.com/nuubos/nuubOS/tree/{tag}).

Upstream archives ({len(listed)}):
""")
        f.write("\n".join(listed) + "\n")
        f.write(f"\nNot included, no license asks for their source ({len(omitted)}):\n")
        f.write("\n".join(omitted) + "\n")
    with open(os.path.join(out, "sources.sha256"), "w") as f:
        f.write("\n".join(listed) + "\n")
    mb = {k: round(v / 2**20) for k, v in sizes.items()}
    print(f"[PASS] legal-info split: {len(listed)} shared archives, {len(listed) - reused} new "
          f"({mb['shared']} MB) in {shared}, {reused} already published ({mb['reused']} MB), "
          f"{len(omitted)} not needed ({mb['omitted']} MB), {len(set(own))} own packages "
          f"({mb['own']} MB) in the release tar")


if __name__ == "__main__":
    main()
