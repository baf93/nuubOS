#!/usr/bin/env python3
"""installed.py REPO ROOTFS_TAR: files our packages install by name (INSTALL, cp,
ln to $(TARGET_DIR)/path in their .mk) that the image does not have."""
import glob
import os
import re
import sys
import tarfile

repo, tar = sys.argv[1:3]
have = {os.path.normpath(n) for n in tarfile.open(tar).getnames()}
checked = 0
for mk in sorted(glob.glob(repo + "/package/*/*/*.mk")):
    pkg = os.path.basename(mk)[:-3]
    if not glob.glob(f"{repo}/output/h700/build/{pkg}-*/.stamp_target_installed"):
        continue
    for line in open(mk).read().replace("\\\n", " ").split("\n"):
        line = line.strip().lstrip("@-")
        if not re.match(r"(\$\(INSTALL\)|install |cp |ln )", line):
            continue
        m = re.fullmatch(r"\$\(TARGET_DIR\)/([^$*]+)", line.split()[-1].strip('"'))
        if m:
            checked += 1
            if os.path.normpath(m[1]) not in have:
                print(f"{pkg}:{m[1]}")
if checked < 200:
    print(f"only {checked} files found in the packages: the test does not read them any more")
