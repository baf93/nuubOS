#!/usr/bin/env python3
# Host test: a scan reads the cover and metadata folders once and never asks
# the card for a name that is not there. On exFAT such a question costs the
# whole folder: 3000 PICO-8 carts kept a core busy for 55 s after every start
# (2026-12-25). Covers (all three extensions, media/covers too), scraped
# titles and list names are still found.
# Run: python3 package/nuubos/nuubos-library/tests/scan-lookups.py
import os, socket, subprocess, sys, tempfile, time

here = os.path.dirname(os.path.abspath(__file__))
src = os.path.join(here, '..', 'src')
t = tempfile.mkdtemp()
run, ud, share = t + '/run', t + '/userdata', t + '/share'
user = 'aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa'
lib = ud + '/library'
for d in (run + '/user', share, ud + '/users/' + user + '/library', ud + '/roms/pico8/media/covers',
          lib + '/metadata/pico8', lib + '/covers/pico8'):
    os.makedirs(d, exist_ok=True)
open(share + '/systems.conf', 'w').write(open(src + '/systems.conf').read())
open(run + '/user/active', 'w').write(user + '\n')
N = 300
for i in range(N):
    open(f'{ud}/roms/pico8/{i}.p8.png', 'wb').write(b'\0' * 64)
    if i % 2:
        open(f'{lib}/metadata/pico8/{i}.p8.txt', 'w').write(f'title=Cart {i}\ngenre=Puzzle\nplayers=1-2\n')
for f in ('covers/pico8/1.p8.png', 'covers/pico8/2.p8.jpg', 'covers/pico8/3.p8.jpeg'):
    open(lib + '/' + f, 'wb').write(b'x')
open(ud + '/roms/pico8/media/covers/4.p8.jpg', 'wb').write(b'x')
open(lib + '/metadata/pico8/5.p8.name', 'w').write('Mine\n')
open(t + '/shim.c', 'w').write('''
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <fcntl.h>
static void miss(const char *p) {
	if (!strstr(p, "/covers/") && !strstr(p, "/metadata/")) return;
	int fd = open(LOG, O_WRONLY | O_CREAT | O_APPEND, 0644);
	dprintf(fd, "%s\\n", p); close(fd);
}
int stat(const char *p, struct stat *s) {
	int r = fstatat(AT_FDCWD, p, s, 0); if (r) miss(p); return r;
}
FILE *fopen(const char *p, const char *m) {
	static FILE *(*real)(const char *, const char *);
	if (!real) real = dlsym(RTLD_NEXT, "fopen");
	FILE *f = real(p, m); if (!f) miss(p); return f;
}
''')
subprocess.check_call(['gcc', '-shared', '-fPIC', '-DLOG="%s/miss"' % t, t + '/shim.c', '-o', t + '/shim.so', '-ldl'])
exe = t + '/libraryd'
subprocess.check_call(['gcc', '-std=c11', '-D_GNU_SOURCE', '-Wall', '-Wextra', '-Werror',
                       '-DRUN_ROOT="%s"' % run, '-DUSERDATA_ROOT="%s"' % ud, '-DSHARE_ROOT="%s"' % share,
                       '-DSTATE_ROOT="%s"' % (t + '/state'), src + '/libraryd.c', '-o', exe, '-lpthread'])
p = subprocess.Popen([exe], env=dict(os.environ, LD_PRELOAD=t + '/shim.so'), stderr=subprocess.DEVNULL)
ok = True


def check(what, good):
    global ok
    ok &= bool(good)
    print('[%s] %s' % ('PASS' if good else 'FAIL', what))


try:
    cat = ''
    for _ in range(100):
        time.sleep(0.1)
        try:
            cat = open(lib + '/catalog.tsv').read()
        except OSError:
            continue
        if cat.count('\n') > N:
            break
    rows = {r.split('\t')[2]: r.split('\t') for r in cat.splitlines() if r.count('\t') > 3}
    check('every cart is in the catalog (%d)' % len(rows), len(rows) == N)
    cover = lambda i: rows.get('pico8/%d.p8.png' % i, [''] * 5)[4]
    check('covers: png, jpg, jpeg, next to the game, none',
          [os.path.basename(cover(i)) for i in range(1, 7)] == ['1.p8.png', '2.p8.jpg', '3.p8.jpeg', '4.p8.jpg', '', ''])
    text = '\n'.join('\t'.join(r) for r in rows.values())
    s = socket.socket(socket.AF_UNIX); s.connect(run + '/libraryd.sock'); s.settimeout(1)
    s.sendall(b'GAMES\n')
    data = b''
    try:
        while True:
            b = s.recv(65536)
            if not b:
                break
            data += b
    except TimeoutError:
        pass
    text += data.decode(errors='replace')
    check('scraped title and list name', 'Cart 7' in text and 'Mine' in text)
    miss = open(t + '/miss').read().splitlines() if os.path.exists(t + '/miss') else []
    check('names asked for that are not there: %d' % len(miss), len(miss) <= 5)
finally:
    p.kill()
sys.exit(not ok)
