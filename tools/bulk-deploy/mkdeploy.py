#!/usr/bin/env python3
# Bulk deploy, step 3, on the host:
#   mkdeploy.py ROOTFS_TAR DEVDIFF OUT_TAR
# the listed members of the image (files, links and the missing directories
# devdiff.sh listed, never other directory entries), owned by root
# (build-deploy.md: a host-owned ./usr broke / once).
# Also writes OUT_TAR.modes ("mode path" of the listed directories).
# On the console: back up the existing files of the list to /userdata, then
# tar xf OUT_TAR -C / and: while read m p; do chmod $m /$p; done < OUT_TAR.modes
import sys, tarfile
want = set(l.strip() for l in open(sys.argv[2]) if l.strip())
with tarfile.open(sys.argv[1]) as t, tarfile.open(sys.argv[3], 'w') as o, open(sys.argv[3] + '.modes', 'w') as modes:
    for m in t:
        n = m.name[2:] if m.name.startswith('./') else m.name
        n = n.rstrip('/')
        if n in want and (m.isfile() or m.issym() or m.isdir()):
            m.name = n; m.uid = m.gid = 0; m.uname = m.gname = 'root'
            o.addfile(m, t.extractfile(m) if m.isfile() else None)
            if m.isdir():
                modes.write('%o %s\n' % (m.mode & 0o7777, n))
            want.discard(n)
print('missing', len(want), sorted(want)[:10])
