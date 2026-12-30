#!/usr/bin/env python3
# Host test: the boards' own ROMs next to arcade games (neogeo.zip...) are not
# listed as games; the same name in another system is.
# Run: python3 package/nuubos/nuubos-library/tests/arcade-bios.py
import os, socket, subprocess, sys, tempfile, time

here = os.path.dirname(os.path.abspath(__file__))
src = os.path.join(here, '..', 'src')
t = tempfile.mkdtemp()
run, ud, share = t + '/run', t + '/userdata', t + '/share'
user = 'aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa'
for d in (run + '/user', ud + '/roms/snes', share, ud + '/users/' + user + '/library'):
    os.makedirs(d, exist_ok=True)
open(share + '/systems.conf', 'w').write(open(src + '/systems.conf').read())
open(run + '/user/active', 'w').write(user + '\n')
for f in ('arcade/garou.zip', 'arcade/neogeo.zip', 'arcade/pgm.7z', 'arcade/pgm2.zip', 'arcade/f355bios.zip', 'arcade/segasp.zip',
          'neogeo/NEOGEO.ZIP', 'neogeo/mslug.zip', 'snes/pgm.zip'):
    os.makedirs(ud + '/roms/' + os.path.dirname(f), exist_ok=True)
    open(ud + '/roms/' + f, 'w').write('z')
open(run + '/ui-ready', 'w').write('ready\n')

exe = t + '/libraryd'
subprocess.check_call(['gcc', '-std=c11', '-D_GNU_SOURCE', '-Wall', '-Wextra', '-Werror',
    '-DRUN_ROOT="%s"' % run, '-DUSERDATA_ROOT="%s"' % ud, '-DSHARE_ROOT="%s"' % share, '-DSTATE_ROOT="%s"' % (t + '/state'),
    src + '/libraryd.c', '-o', exe, '-lpthread'])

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
        if data.decode().endswith('end=1\n'):
            break
    s.close()
    return data.decode()

def wait_games(n, seconds):
    for _ in range(int(seconds * 10)):
        st = cmd('STATUS')
        if 'scanning=0' in st and ('games=%d\n' % n) in st:
            return True
        time.sleep(0.1)
    return False

p = subprocess.Popen([exe], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
try:
    wait_games(4, 8)
    got = sorted(l.split('\t')[2] for s in ('arcade', 'neogeo', 'snes') for l in cmd('GAMES\tsystem:' + s).splitlines()
                 if l.startswith('game='))
finally:
    p.kill()
ok = got == ['garou', 'mslug', 'pgm', 'pgm2']
print('[PASS] arcade-bios' if ok else '[FAIL] arcade-bios: %s' % got)
sys.exit(not ok)
