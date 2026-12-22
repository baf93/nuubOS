#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""nuubos-app-get: downloads a third-party application for nuubos-portsd.

A system application manifest (/usr/share/nuubos/applications/<id>.app)
may name the official release of a third-party application instead of
shipping it in the image (KOReader, nightly 4):

    GET=github:<owner>/<repo>:<asset pattern>:<folder in the archive>

On the user's request portsd runs this helper:

    nuubos-app-get check <owner/repo> <pattern>
        @latest <release tag>
    nuubos-app-get install <owner/repo> <pattern> <folder> <root>
        @progress <percent>... then @done <release tag>
    nuubos-app-get remove <root>
        @done

Failures print "@error network|space|archive|checksum|write" and exit 1.

The release comes from the project's own GitHub releases (latest release,
the first asset whose name matches the pattern) and must match the SHA-256
GitHub publishes for that asset. The archive (.tar.xz, .tar.gz or .zip) is
extracted into a staging folder next to <root>, keeping only the members
under <folder> (regular files and directories: no links, no paths outside
the tree), then swapped in for <root>. <root>/.nuubos-version names the
installed release. SIGTERM stops the work and removes the partial files.
"""

import fnmatch
import hashlib
import json
import os
import shutil
import signal
import ssl
import stat
import sys
import tarfile
import urllib.request
import zipfile

API = os.environ.get("NUUBOS_APP_GET_API", "https://api.github.com")
VERSION_FILE = ".nuubos-version"
TIMEOUT = 30
CHUNK = 64 * 1024
cleanup_paths = []


def emit(line):
    sys.stdout.write(line + "\n")
    sys.stdout.flush()


def fail(reason):
    remove_partial()
    emit("@error " + reason)
    sys.exit(1)


def remove_partial():
    for path in cleanup_paths:
        if os.path.isdir(path) and not os.path.islink(path):
            shutil.rmtree(path, ignore_errors=True)
        elif os.path.lexists(path):
            try:
                os.unlink(path)
            except OSError:
                pass


def on_term(_signum, _frame):
    remove_partial()
    sys.exit(1)


def request(url):
    req = urllib.request.Request(url, headers={
        "User-Agent": "nuubOS-app-get",
        "Accept": "application/vnd.github+json" if url.startswith(API) else "*/*",
    })
    context = ssl.create_default_context() if url.startswith("https:") else None
    return urllib.request.urlopen(req, timeout=TIMEOUT, context=context)


def latest(repo, pattern):
    """(tag, asset name, url, size, sha256) of the latest release."""
    try:
        with request("%s/repos/%s/releases/latest" % (API, repo)) as r:
            release = json.load(r)
    except Exception:
        fail("network")
    tag = str(release.get("tag_name") or "").strip()
    for asset in release.get("assets") or []:
        name = str(asset.get("name") or "")
        if not fnmatch.fnmatchcase(name, pattern):
            continue
        digest = str(asset.get("digest") or "")
        if not tag or not digest.startswith("sha256:") or len(digest) != 7 + 64:
            fail("checksum")
        return tag, name, asset.get("browser_download_url"), int(asset.get("size") or 0), digest[7:].lower()
    fail("network")


def safe_tag(tag):
    keep = "".join(c for c in tag if c.isalnum() or c in "._-+")
    return keep[:40] or "unknown"


def download(url, size, dest, sha256):
    digest = hashlib.sha256()
    done = 0
    last = -1
    try:
        with request(url) as r, open(dest, "wb") as out:
            total = size or int(r.headers.get("Content-Length") or 0)
            while True:
                chunk = r.read(CHUNK)
                if not chunk:
                    break
                out.write(chunk)
                digest.update(chunk)
                done += len(chunk)
                if total:
                    percent = min(90, done * 90 // total)
                    if percent != last:
                        emit("@progress %d" % percent)
                        last = percent
            out.flush()
            os.fsync(out.fileno())
    except OSError as e:
        fail("space" if getattr(e, "errno", None) == 28 else "network")
    except Exception:
        fail("network")
    if digest.hexdigest() != sha256:
        fail("checksum")


def member_path(name, folder):
    """The path of an archive member inside <folder>, or None."""
    name = name.replace("\\", "/").lstrip("./")
    prefix = folder.strip("/") + "/" if folder.strip("/") else ""
    if prefix and not name.startswith(prefix):
        return None
    rel = name[len(prefix):].strip("/")
    if not rel or any(part in ("", ".", "..") for part in rel.split("/")):
        return None
    return rel


def extract(archive, folder, staging):
    count = 0
    os.makedirs(staging)
    try:
        if zipfile.is_zipfile(archive):
            with zipfile.ZipFile(archive) as z:
                for info in z.infolist():
                    rel = member_path(info.filename, folder)
                    if rel is None:
                        continue
                    mode = info.external_attr >> 16
                    if stat.S_ISLNK(mode):
                        continue
                    target = os.path.join(staging, rel)
                    if info.is_dir():
                        os.makedirs(target, exist_ok=True)
                        continue
                    os.makedirs(os.path.dirname(target), exist_ok=True)
                    with z.open(info) as src, open(target, "wb") as out:
                        shutil.copyfileobj(src, out, CHUNK)
                    os.chmod(target, 0o755 if mode & 0o111 else 0o644)
                    count += 1
        else:
            with tarfile.open(archive) as t:
                for info in t:
                    rel = member_path(info.name, folder)
                    if rel is None:
                        continue
                    target = os.path.join(staging, rel)
                    if info.isdir():
                        os.makedirs(target, exist_ok=True)
                        continue
                    if not info.isfile():
                        continue
                    os.makedirs(os.path.dirname(target), exist_ok=True)
                    src = t.extractfile(info)
                    with src, open(target, "wb") as out:
                        shutil.copyfileobj(src, out, CHUNK)
                    os.chmod(target, 0o755 if info.mode & 0o111 else 0o644)
                    count += 1
    except OSError as e:
        fail("space" if e.errno == 28 else "write")
    except Exception:
        fail("archive")
    if not count:
        fail("archive")


def sync_tree(path):
    for base, _dirs, files in os.walk(path):
        for name in files:
            try:
                fd = os.open(os.path.join(base, name), os.O_RDONLY)
                os.fsync(fd)
                os.close(fd)
            except OSError:
                pass


def install(repo, pattern, folder, root):
    root = os.path.abspath(root)
    parent, base = os.path.split(root)
    if not base or not os.path.isdir(parent):
        fail("write")
    tag, name, url, size, sha256 = latest(repo, pattern)
    st = os.statvfs(parent)
    # The archive, the extracted tree (a few times the archive) and the old
    # tree until the swap.
    if size and st.f_bavail * st.f_frsize < size * 5:
        fail("space")
    archive = os.path.join(parent, ".%s.download" % base)
    staging = os.path.join(parent, ".%s.staging" % base)
    old = os.path.join(parent, ".%s.old" % base)
    cleanup_paths[:] = [archive, staging]
    remove_partial()
    shutil.rmtree(old, ignore_errors=True)
    emit("@progress 0")
    download(url, size, archive, sha256)
    extract(archive, folder, staging)
    emit("@progress 95")
    with open(os.path.join(staging, VERSION_FILE), "w") as f:
        f.write(safe_tag(tag) + "\n")
    sync_tree(staging)
    os.unlink(archive)
    cleanup_paths[:] = [staging]
    try:
        if os.path.lexists(root):
            os.rename(root, old)
        os.rename(staging, root)
    except OSError:
        if not os.path.lexists(root) and os.path.lexists(old):
            os.rename(old, root)
        fail("write")
    cleanup_paths[:] = []
    shutil.rmtree(old, ignore_errors=True)
    emit("@progress 100")
    emit("@done " + safe_tag(tag))


def remove(root):
    root = os.path.abspath(root)
    if os.path.islink(root):
        os.unlink(root)
    elif os.path.isdir(root):
        shutil.rmtree(root, ignore_errors=True)
    if os.path.lexists(root):
        fail("write")
    emit("@done")


def main(argv):
    signal.signal(signal.SIGTERM, on_term)
    if len(argv) == 3 and argv[0] == "check":
        tag = latest(argv[1], argv[2])[0]
        emit("@latest " + safe_tag(tag))
    elif len(argv) == 5 and argv[0] == "install":
        install(argv[1], argv[2], argv[3], argv[4])
    elif len(argv) == 2 and argv[0] == "remove":
        remove(argv[1])
    else:
        sys.stderr.write(__doc__)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
