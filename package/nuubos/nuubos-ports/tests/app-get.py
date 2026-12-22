#!/usr/bin/env python3
# Host test: nuubos-app-get (third-party applications downloaded on request,
# KOReader) against a local fake of the GitHub releases API.
# Run: python3 package/nuubos/nuubos-ports/tests/app-get.py
import hashlib, http.server, io, json, os, subprocess, sys, tarfile, tempfile, threading, zipfile

here = os.path.dirname(os.path.abspath(__file__))
helper = os.path.join(here, '..', 'src', 'app-get.py')
t = tempfile.mkdtemp()
failed = 0


def check(name, ok):
    global failed
    print('[%s] %s' % ('PASS' if ok else 'FAIL', name))
    if not ok:
        failed += 1


def tar_xz(members):
    buf = io.BytesIO()
    with tarfile.open(fileobj=buf, mode='w:xz') as tf:
        for name, data, kind in members:
            info = tarfile.TarInfo(name)
            if kind == 'dir':
                info.type = tarfile.DIRTYPE
                info.mode = 0o755
                tf.addfile(info)
            elif kind == 'link':
                info.type = tarfile.SYMTYPE
                info.linkname = data
                tf.addfile(info)
            else:
                info.size = len(data)
                info.mode = 0o755 if kind == 'exec' else 0o644
                tf.addfile(info, io.BytesIO(data))
    return buf.getvalue()


archive = tar_xz([
    ('bin/koreader', '../lib/koreader/koreader.sh', 'link'),
    ('lib/koreader', None, 'dir'),
    ('lib/koreader/reader.lua', b'-- reader\n', 'file'),
    ('lib/koreader/luajit', b'\x7fELF', 'exec'),
    ('lib/koreader/frontend/ui.lua', b'-- ui\n', 'file'),
    ('lib/koreader/../escape', b'no', 'file'),
    ('lib/koreader/libs/link.so', 'libz.so', 'link'),
    ('share/doc/README', b'doc', 'file'),
])
zbuf = io.BytesIO()
with zipfile.ZipFile(zbuf, 'w') as z:
    z.writestr('app/run.sh', '#!/bin/sh\n')
zipped = zbuf.getvalue()
state = {'digest': 'sha256:' + hashlib.sha256(archive).hexdigest(), 'tag': 'v2026.07.1', 'body': archive,
         'name': 'koreader-linux-arm64-v2026.07.1.tar.xz'}


class Handler(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def do_GET(self):
        if self.path == '/repos/koreader/koreader/releases/latest':
            body = json.dumps({'tag_name': state['tag'], 'assets': [
                {'name': 'koreader-android-arm64.apk', 'size': 3, 'digest': 'sha256:' + '0' * 64,
                 'browser_download_url': 'http://127.0.0.1:%d/apk' % port},
                {'name': state['name'], 'size': len(state['body']), 'digest': state['digest'],
                 'browser_download_url': 'http://127.0.0.1:%d/asset' % port}]}).encode()
        elif self.path == '/asset':
            body = state['body']
        else:
            self.send_response(404)
            self.end_headers()
            return
        self.send_response(200)
        self.send_header('Content-Length', str(len(body)))
        self.end_headers()
        self.wfile.write(body)


server = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Handler)
port = server.server_address[1]
threading.Thread(target=server.serve_forever, daemon=True).start()
env = dict(os.environ, NUUBOS_APP_GET_API='http://127.0.0.1:%d' % port)


def run(*args):
    p = subprocess.run([sys.executable, '-I', helper] + list(args), env=env, capture_output=True, text=True)
    return p.returncode, p.stdout


root = t + '/apps/koreader'
os.makedirs(t + '/apps')
rc, out = run('check', 'koreader/koreader', 'koreader-linux-arm64-*.tar.xz')
check('check gives the latest tag', rc == 0 and '@latest v2026.07.1\n' in out)
rc, out = run('install', 'koreader/koreader', 'koreader-linux-arm64-*.tar.xz', 'lib/koreader', root)
check('install done', rc == 0 and out.rstrip().endswith('@done v2026.07.1') and '@progress 100' in out)
check('only the folder, stripped', sorted(os.listdir(root)) == ['.nuubos-version', 'frontend', 'luajit', 'reader.lua'])
check('version file', open(root + '/.nuubos-version').read() == 'v2026.07.1\n')
check('exec bit kept', os.access(root + '/luajit', os.X_OK) and not os.access(root + '/reader.lua', os.X_OK))
check('nothing outside the tree', not os.path.exists(t + '/apps/escape') and not os.path.exists(t + '/escape'))
check('no partial files', sorted(os.listdir(t + '/apps')) == ['koreader'])
# Settings the application wrote stay out of its folder; an update replaces
# the folder as a whole.
open(root + '/stale.lua', 'w').write('old')
state['tag'] = 'v2026.12.0'
rc, out = run('install', 'koreader/koreader', 'koreader-linux-arm64-*.tar.xz', 'lib/koreader', root)
check('update replaces the tree', rc == 0 and not os.path.exists(root + '/stale.lua')
      and open(root + '/.nuubos-version').read() == 'v2026.12.0\n')
# A corrupted download: the installed release stays.
state['body'] = archive[:-10] + b'0123456789'
state['tag'] = 'v2027.01.0'
rc, out = run('install', 'koreader/koreader', 'koreader-linux-arm64-*.tar.xz', 'lib/koreader', root)
check('checksum mismatch refused', rc == 1 and '@error checksum' in out
      and open(root + '/.nuubos-version').read() == 'v2026.12.0\n'
      and sorted(os.listdir(t + '/apps')) == ['koreader'])
# No digest published: refused.
state['body'], state['digest'] = archive, ''
rc, out = run('install', 'koreader/koreader', 'koreader-linux-arm64-*.tar.xz', 'lib/koreader', root)
check('no digest refused', rc == 1 and '@error checksum' in out)
# No matching asset.
state['digest'] = 'sha256:' + hashlib.sha256(archive).hexdigest()
rc, out = run('check', 'koreader/koreader', 'nothing-*.tar.xz')
check('no asset', rc == 1 and '@error network' in out)
# Nothing of the folder in the archive.
rc, out = run('install', 'koreader/koreader', 'koreader-linux-arm64-*.tar.xz', 'lib/other', t + '/apps/other')
check('empty folder is an archive error', rc == 1 and '@error archive' in out and not os.path.exists(t + '/apps/other'))
# A zip release.
state['body'], state['name'] = zipped, 'tool-arm64.zip'
state['digest'] = 'sha256:' + hashlib.sha256(zipped).hexdigest()
rc, out = run('install', 'koreader/koreader', 'tool-*.zip', 'app', t + '/apps/tool')
check('zip release', rc == 0 and os.path.exists(t + '/apps/tool/run.sh'))
rc, out = run('remove', root)
check('remove', rc == 0 and '@done' in out and not os.path.exists(root))
rc, out = run('remove', root)
check('remove twice is fine', rc == 0)
server.shutdown()
print('[%s] app-get' % ('PASS' if not failed else 'FAIL'))
sys.exit(1 if failed else 0)
