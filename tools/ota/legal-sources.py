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
tools are not distributed.
"""
import csv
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


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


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
    sizes = {"shared": 0, "omitted": 0, "own": 0}
    with open(os.path.join(legal, "manifest.csv"), newline="") as f:
        rows = list(csv.DictReader(f))
    for row in rows:
        pkg = f"{row['PACKAGE']}-{row['VERSION']}"
        src = os.path.join(legal, "sources", pkg)
        if not os.path.isdir(src):
            continue
        local = row["SOURCE SITE"].startswith("/")
        for name in sorted(os.listdir(src)):
            path = os.path.join(src, name)
            size = os.path.getsize(path)
            if local or PATCH_NAMES.search(name):
                link_or_copy(path, os.path.join(stage, "sources", pkg, name))
                if local:
                    sizes["own"] += size
                    own.append(pkg)
                continue
            reason = NO_SOURCE.get(row["PACKAGE"])
            if reason is None and permissive(row["LICENSE"]):
                reason = f"permissive terms ({row['LICENSE']}), license text in licenses/{pkg}/"
            if reason:
                omitted.append(f"{pkg}/{name}: {reason}")
                sizes["omitted"] += size
                continue
            link_or_copy(path, os.path.join(shared, pkg, name))
            listed.append(f"{sha256(path)}  {pkg}/{name}")
            sizes["shared"] += size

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
  the tag {tag} (https://github.com/baf93/nuubOS/tree/{tag}).

Upstream archives ({len(listed)}):
""")
        f.write("\n".join(listed) + "\n")
        f.write(f"\nNot included, no license asks for their source ({len(omitted)}):\n")
        f.write("\n".join(omitted) + "\n")
    with open(os.path.join(out, "sources.sha256"), "w") as f:
        f.write("\n".join(listed) + "\n")
    mb = {k: round(v / 2**20) for k, v in sizes.items()}
    print(f"[PASS] legal-info split: {len(listed)} shared archives ({mb['shared']} MB) in {shared}, "
          f"{len(omitted)} not needed ({mb['omitted']} MB), {len(set(own))} own packages "
          f"({mb['own']} MB) in the release tar")


if __name__ == "__main__":
    main()
