#!/usr/bin/env python3
# Host test: games copied into roms/ show up without a SCAN (roms watches,
# rescan after ROM_QUIET_MS of quiet), new folders included; hidden runtime
# files rescan nothing.
# Run: python3 package/nuubos/nuubos-library/tests/roms-watch.py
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
open(ud + '/roms/snes/Zelda.sfc', 'w').write('z')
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

fails = 0
def check(name, cond):
    global fails
    if not cond:
        print('[FAIL]', name); fails += 1

def rescans():
    return open(t + '/log').read().count('roms changed: rescan')

proc = subprocess.Popen([exe], stderr=open(t + '/log', 'a'))
check('start scan', wait_games(1, 5))
time.sleep(4)  # a late rescan for the folders the test just made
base = rescans()

open(ud + '/roms/snes/Metroid.sfc', 'w').write('m')
check('copied game listed without SCAN', wait_games(2, 8))
check('one rescan for it', rescans() == base + 1)

# A whole folder copied in: the folder appears first, its files after.
os.makedirs(ud + '/roms/snes/Collection')
time.sleep(0.5)
open(ud + '/roms/snes/Collection/Mario.sfc', 'w').write('a')
check('game in a new folder listed', wait_games(3, 8))
time.sleep(0.5)
open(ud + '/roms/snes/Collection/Kart.sfc', 'w').write('k')
check('later file in the new folder listed', wait_games(4, 8))

# Hidden runtime files are no news.
time.sleep(4)
before = rescans()
open(ud + '/roms/snes/.cache', 'w').write('x')
time.sleep(4)
check('hidden file rescans nothing', rescans() == before)

# A console whose clock is behind the folders' dates (never set, a card filled
# on a PC): one scan, not one after the other.
proc.terminate(); proc.wait()
for d in (ud + '/roms', ud + '/roms/snes', ud + '/roms/snes/Collection'):
    os.utime(d, (time.time() + 86400 * 365,) * 2)
before = rescans()
proc = subprocess.Popen([exe], stderr=open(t + '/log', 'a'))
check('start scan with dates in the future', wait_games(4, 5))
time.sleep(8)
check('dates in the future: no scan after scan (%d)' % (rescans() - before), rescans() == before)
open(ud + '/roms/snes/Later.sfc', 'w').write('l')
check('a copied game is still seen', wait_games(5, 8))

proc.terminate(); proc.wait()
print('roms-watch: %s' % ('FAIL' if fails else 'PASS'))
sys.exit(1 if fails else 0)
