#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Pinned versions against upstream (docs/technical/releasing.md: a new
codename branch starts with a version update).

  tools/versions/check.sh            # runs Buildroot show-info in the container, then this
  python3 -I tools/versions/check.py SHOW_INFO.json [--md OUT.md]

For every target package of the image (Buildroot `show-info`) it finds the
latest upstream release:
  - GitHub sources: the newest release tag (`gh api`, read-only), or for a
    package pinned to a commit, how many commits the default branch is ahead
    and the date of its head;
  - the kernel: kernel.org's latest stable;
  - everything else: release-monitoring.org (Anitya) through its Buildroot
    package mapping (the same one Buildroot's pkg-stats uses), else by name.
Prints a table (package, pinned, latest, state) and can write it as Markdown.
Nothing is changed: deciding and updating is done by hand, block by block.
"""
import json
import re
import subprocess
import sys
import urllib.parse
import urllib.request
from concurrent.futures import ThreadPoolExecutor

UA = {'User-Agent': 'nuubos-version-check/1'}
SHA = re.compile(r'^[0-9a-f]{40}$')
PRE = re.compile(r'rc\d|alpha|beta|pre', re.I)
# Buildroot name -> Anitya project name, where they differ.
ANITYA = {
    'linux': 'linux', 'linux-headers': None, 'uboot': 'u-boot', 'mesa3d': 'mesa',
    'gcc-final': 'gcc', 'libzlib': 'zlib', 'libopenssl': 'openssl', 'libcurl': 'curl',
    'libglib2': 'glib', 'bluez5_utils': 'bluez', 'sdl2': 'SDL2', 'python3': 'python',
    'libdrm': 'libdrm', 'jpeg-turbo': 'libjpeg-turbo', 'libkrb5': 'krb5',
    'libsoup3': 'libsoup', 'xutil_util-macros': None, 'udev': None, 'libudev': None,
    'skeleton-init-common': None, 'skeleton-init-sysv': None,
}
# GitHub repositories whose package follows another branch than the default.
BRANCH = {'libretro/yabause': 'yabasanshiro'}


def fetch(url, timeout=20):
    with urllib.request.urlopen(urllib.request.Request(url, headers=UA), timeout=timeout) as r:
        return json.load(r)


def gh(path):
    out = subprocess.run(['gh', 'api', path], capture_output=True, text=True, timeout=60)
    return json.loads(out.stdout) if out.returncode == 0 and out.stdout.strip() else None


def github_repo(uris):
    for u in uris:
        m = re.search(r'github\.com[/:]([^/]+)/([^/#?]+?)(?:\.git)?(?:/|$|#)', u)
        if m:
            return '%s/%s' % (m.group(1), m.group(2))
    return None


def vkey(v, repo=''):
    # Tags carry the project name ('pcre2-10.49', 'libnl3_12_0') and letter
    # releases exist ('2026f'): drop the name, count a trailing letter.
    t = v
    name = repo.split('/')[-1].lower()
    for pre in (name, name[3:] if name.startswith('lib') else None):
        if pre and t.lower().startswith(pre):
            t = t[len(pre):]
            break
    t = re.sub(r'^[^0-9]*', '', t)
    k = [int(x) for x in re.findall(r'\d+', t)][:6]
    m = re.search(r'\d([a-z])$', t)
    return k + [ord(m.group(1))] if m else k


def latest_github(repo, pinned):
    if SHA.match(pinned):
        branch = BRANCH.get(repo) or (gh('repos/%s' % repo) or {}).get('default_branch', 'master')
        cmp = gh('repos/%s/compare/%s...%s' % (repo, pinned, branch))
        if not cmp:
            return '?', 'commit not found upstream'
        ahead = cmp.get('ahead_by', 0)
        date = (cmp.get('commits') or [{}])[-1].get('commit', {}).get('committer', {}).get('date', '')[:10]
        return ('HEAD %s' % date if ahead else 'HEAD'), ('%d commits behind' % ahead if ahead else 'current')
    rel = gh('repos/%s/releases/latest' % repo)
    tag = rel.get('tag_name') if rel else None
    if tag and PRE.search(tag):
        tag = None
    if not tag:
        tags = gh('repos/%s/tags?per_page=50' % repo) or []
        names = [t['name'] for t in tags if re.search(r'\d', t['name']) and not PRE.search(t['name'])]
        tag = max(names, key=lambda n: vkey(n, repo)) if names else None
    return (tag or '?'), state(pinned, tag, repo)


def latest_buildroot_map(name):
    q = urllib.parse.urlencode({'name': name, 'distribution': 'Buildroot'})
    try:
        items = fetch('https://release-monitoring.org/api/v2/packages/?' + q).get('items', [])
    except Exception:
        return None
    return (items[0].get('stable_version') or None) if items else None


def latest_kernel():
    try:
        return fetch('https://www.kernel.org/releases.json').get('latest_stable', {}).get('version')
    except Exception:
        return None


def latest_anitya(name):
    q = urllib.parse.urlencode({'name': name, 'items_per_page': 5})
    try:
        items = fetch('https://release-monitoring.org/api/v2/projects/?' + q).get('items', [])
    except Exception:
        return None
    exact = [i for i in items if i.get('name', '').lower() == name.lower()] or items
    for i in exact:
        v = i.get('stable_versions') or []
        if v:
            return v[0]
    return None


def state(pinned, latest, repo=''):
    if not latest or latest == '?':
        return 'unknown'
    p, l = vkey(pinned), vkey(latest, repo)
    if not p or not l:
        return 'check by hand'
    return 'current' if p >= l else 'update'


def check(item):
    name, info = item
    pinned = info.get('version') or ''
    uris = [u.split('+', 1)[-1] for d in info.get('downloads', []) for u in d.get('uris', [])]
    repo = github_repo(uris)
    try:
        if repo:
            latest, st = latest_github(repo, pinned)
            return name, pinned, latest, st, 'github:' + repo
        if name == 'linux':
            latest = latest_kernel()
            return name, pinned, latest or '?', state(pinned, latest), 'kernel.org'
        an = ANITYA.get(name, name)
        if an is None:
            return name, pinned, '', 'skipped', ''
        latest = latest_buildroot_map(name)
        if latest:
            return name, pinned, latest, state(pinned, latest), 'anitya:buildroot/' + name
        latest = latest_anitya(an)
        return name, pinned, latest or '?', state(pinned, latest), 'anitya:' + an
    except Exception as e:  # one package never stops the table
        return name, pinned, '?', 'error: %s' % e, ''


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    info = json.load(open(sys.argv[1]))
    items = sorted((n, i) for n, i in info.items()
                   if i.get('type') in ('target', 'bootloader', 'linux') and not i.get('virtual') and i.get('version'))
    # Our own packages (version 0.1.0, local site) have no upstream.
    items = [(n, i) for n, i in items if not n.startswith(('nuubos', 'nuubui', 'gl-nuubos'))]
    with ThreadPoolExecutor(8) as ex:
        rows = list(ex.map(check, items))
    order = {'update': 0, 'check by hand': 1, 'unknown': 2}
    rows.sort(key=lambda r: (order.get(r[3].split(' ')[0], 3 if 'behind' not in r[3] else 0), r[0]))
    w = max(len(r[0]) for r in rows)
    for r in rows:
        print('%-*s  %-28s  %-24s  %s' % (w, r[0], r[1][:28], r[2][:24], r[3]))
    if '--md' in sys.argv:
        out = sys.argv[sys.argv.index('--md') + 1]
        with open(out, 'w') as f:
            f.write('| Package | Pinned | Latest upstream | State | Source |\n|---|---|---|---|---|\n')
            for r in rows:
                f.write('| %s | %s | %s | %s | %s |\n' % r)
    n = sum(1 for r in rows if r[3] == 'update' or 'behind' in r[3])
    print('\n%d packages, %d with a newer upstream' % (len(rows), n))


if __name__ == '__main__':
    main()
