#!/usr/bin/env python3
# Host test: Nintendo 3DS games of Pocket Native (2026-12-22). The kit's
# folder copied into roms/3ds: each launcher script whose game was built
# (games/<title id>/title.so) is a 3DS game named as the script; its
# Download Play launcher with nothing to lend, a launcher of a build cut
# short, the engine's own files and the copied ROMs are not.
# Run: python3 package/nuubos/nuubos-library/tests/pocket-native.py
import os, socket, subprocess, sys, tempfile, time

here = os.path.dirname(os.path.abspath(__file__))
src = os.path.join(here, '..', 'src')
t = tempfile.mkdtemp()
run, ud, share = t + '/run', t + '/userdata', t + '/share'
user = 'aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa'
pn = ud + '/roms/3ds/Pocket Native'
mk7, broken = '0004000000030700', '0004000000055D00'
for d in (run + '/user', share, pn + '/engine/titles/' + mk7, pn + '/games/' + mk7 + '/vertex',
          pn + '/games/' + broken, pn + '/games/download-play', pn + '/roms', ud + '/roms/ports'):
    os.makedirs(d, exist_ok=True)
open(share + '/systems.conf', 'w').write(open(src + '/systems.conf').read())
open(run + '/user/active', 'w').write(user + '\n')
def w(p, data): open(p, 'w').write(data)
def launcher(tid):
    return '#!/bin/bash\nd="$(dirname "$0")"; [ -f "$d/engine/run" ] || d="$d/Pocket Native"\nexec "$d/engine/run" %s\n' % tid
w(pn + '/Mario Kart 7.sh', launcher(mk7))
w(pn + '/Download Play.sh', launcher('download-play'))
w(pn + '/Half Built.sh', launcher(broken))      # no title.so: the build stopped
w(pn + '/games/' + mk7 + '/title.so', 'elf')
w(pn + '/roms/' + mk7 + '.3ds', 'ncsd')
w(pn + '/engine/run', '#!/bin/bash\n')
w(pn + '/engine/power', '#!/bin/sh\n')
w(pn + '/engine/titles/' + mk7 + '/profile.toml', '')
w(ud + '/roms/ports/A Port.sh', '#!/bin/bash\n')

exe = t + '/libraryd'
subprocess.check_call(['gcc', '-std=c11', '-D_GNU_SOURCE', '-Wall', '-Wextra', '-Werror',
    '-DRUN_ROOT="%s"' % run, '-DUSERDATA_ROOT="%s"' % ud, '-DSHARE_ROOT="%s"' % share,
    '-DSTATE_ROOT="%s"' % (t + '/state'), src + '/libraryd.c', '-o', exe, '-lpthread'])
proc = subprocess.Popen([exe], stderr=open(t + '/log', 'w'))
fails = 0
def check(name, cond):
    global fails
    if not cond:
        print('[FAIL]', name); fails += 1

def cmd(line):
    s = socket.socket(socket.AF_UNIX)
    for _ in range(50):
        try:
            s.connect(run + '/libraryd.sock'); break
        except OSError:
            time.sleep(0.1)
    s.sendall((line + '\n').encode())
    data = b''
    s.settimeout(2)
    while True:
        try:
            chunk = s.recv(65536)
        except socket.timeout:
            break
        if not chunk: break
        data += chunk
        txt = data.decode()
        if txt.endswith('end=1\n') or (not txt.startswith(('game=', 'user=')) and txt.endswith('\n')):
            break
    s.close()
    return data.decode()

def titles(scope):
    return sorted(l[5:].split('\t')[2] for l in cmd('GAMES\t' + scope).splitlines() if l.startswith('game='))

try:
    for _ in range(50):
        st = cmd('STATUS')
        if 'scanning=0' in st and 'games=' in st and 'games=0' not in st: break
        time.sleep(0.1)
    check('only the built game is a 3DS game', titles('system:3ds') == ['Mario Kart 7'])
    check('ports unchanged', titles('system:ports') == ['A Port'])
    check('nothing else listed', '\ngames=2\n' in '\n' + cmd('STATUS'))
    # The game appears once its build is complete.
    w(pn + '/games/' + broken + '/title.so', 'elf')
    cmd('SCAN')
    for _ in range(50):
        if titles('system:3ds') == ['Half Built', 'Mario Kart 7']: break
        time.sleep(0.1)
    check('a finished build is listed', titles('system:3ds') == ['Half Built', 'Mario Kart 7'])
finally:
    proc.terminate(); proc.wait()
if fails:
    print(open(t + '/log').read())
    sys.exit(1)
print('[PASS] pocket-native')
