#!/usr/bin/env python3
# Bulk deploy, step 3, on the host:
#   mkdeploy.py ROOTFS_TAR DEVDIFF OUT_TAR
# the listed members of the image, files and links only (no directory
# entries), owned by root (build-deploy.md: a host-owned ./usr broke / once).
# On the console: back up the existing files of the list to /userdata, then
# tar xf OUT_TAR -C /.
import sys, tarfile
want = set(l.strip() for l in open(sys.argv[2]) if l.strip())
with tarfile.open(sys.argv[1]) as t, tarfile.open(sys.argv[3], 'w') as o:
    for m in t:
        n = m.name[2:] if m.name.startswith('./') else m.name
        if n in want and (m.isfile() or m.issym()):
            m.name = n; m.uid = m.gid = 0; m.uname = m.gname = 'root'
            o.addfile(m, t.extractfile(m) if m.isfile() else None)
            want.discard(n)
print('missing', len(want), sorted(want)[:10])
