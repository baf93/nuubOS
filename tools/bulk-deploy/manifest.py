#!/usr/bin/env python3
# Bulk deploy (docs/dev/build-deploy.md), step 1, on the host:
#   manifest.py ROOTFS_TAR OUT_DIR [EXCLUDED_PATH ...]
# writes OUT_DIR/new.md5 (files) and OUT_DIR/new.lnk (symlinks) of the image,
# minus what a console keeps its own and the paths given.
import sys, tarfile, hashlib, re
tar, out = sys.argv[1], sys.argv[2]
SKIP = re.compile(r'^(dev/|proc/|sys/|run/|tmp/|userdata/|etc/(group|passwd|shadow|timezone|localtime|dropbear|os-release|hostname)(/|$))')
EXCLUDE = set(sys.argv[3:])
with tarfile.open(tar) as t, open(out + '/new.md5', 'w') as md5, open(out + '/new.lnk', 'w') as lnk:
    for m in t:
        n = m.name[2:] if m.name.startswith('./') else m.name
        if not n or SKIP.match(n) or n in EXCLUDE:
            continue
        if m.issym():
            lnk.write('%s\t%s\n' % (n, m.linkname))
        elif m.isfile():
            md5.write('%s  /%s\n' % (hashlib.md5(t.extractfile(m).read()).hexdigest(), n))
