#!/usr/bin/env python3
# Host test: libraryd with the sheets in the packs (meta-store.h).
# Run: python3 package/nuubos/nuubos-library/tests/sheets-pack.py
import os, socket, subprocess, sys, tempfile, time

here = os.path.dirname(os.path.abspath(__file__))
src = os.path.join(here, '..', 'src')
t = tempfile.mkdtemp()
run, ud, share = t + '/run', t + '/userdata', t + '/share'
user = 'aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa'
for d in (run + '/user', ud + '/roms/snes', ud + '/roms/gba', share, ud + '/library/metadata/snes',
          ud + '/library/covers/snes', ud + '/users/' + user + '/library'):
    os.makedirs(d, exist_ok=True)
open(share + '/systems.conf', 'w').write(open(src + '/systems.conf').read())
open(run + '/user/active', 'w').write(user + '\n')
for name, size in (('Super Mario World', 100), ('Zelda', 200), ('Mario Kart', 300)):
    open(ud + '/roms/snes/%s.sfc' % name, 'w').write('x' * size)
open(ud + '/roms/gba/Metroid Fusion.gba', 'w').write('m' * 50)
open(ud + '/library/covers/snes/Zelda.png', 'w').write('png')
open(ud + '/library/covers/snes/Mario Kart.png', 'w').write('png')
meta = ud + '/library/metadata/snes/'
sheets = {'Super Mario World': 'release=1990-11-21\ngenre=Platform, Action\nplayers=1-2\ntitle=Known\nmatch=user\n',
          'Mario Kart': 'release=19920827T000000\ngenre=Racing\nplayers=1-4\n',
          'Zelda': 'release=1991\ndescription=An adventure\nlang=en\ndescription@en=An adventure\ndescription@it=Avventura\n'}
def rec(k, v): return '=%d %s\n%s\n' % (len(v), k, v)
open(meta + 'games.pack', 'w').write('=4 Zelda\nold=\n' + ''.join(rec(k, v) for k, v in sheets.items()))
os.makedirs(t + '/state/users/' + user, exist_ok=True)
open(t + '/state/users/' + user + '/localization.conf', 'w').write('LANGUAGE=it\n')

exe = t + '/libraryd'
subprocess.check_call(['gcc', '-std=c11', '-D_GNU_SOURCE', '-Wall', '-Wextra', '-Werror',
    '-DRUN_ROOT="%s"' % run, '-DUSERDATA_ROOT="%s"' % ud, '-DSHARE_ROOT="%s"' % share, '-DSTATE_ROOT="%s"' % (t + '/state'),
    src + '/libraryd.c', '-o', exe, '-lpthread'])

def start():
    return subprocess.Popen([exe], stderr=open(t + '/log', 'a'))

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
        if txt.endswith('end=1\n') or (txt.startswith(('OK', 'ERR')) and txt.endswith('\n')):
            break
    s.close()
    return data.decode()


fails = 0
def check(name, cond):
    global fails
    if not cond:
        print('[FAIL]', name); fails += 1
def games():
    return {l.split('\t')[0][5:]: l for l in cmd('GAMES\tsystem:snes').splitlines() if l.startswith('game=')}
def wait(f):
    for _ in range(80):
        if f(): return True
        time.sleep(0.1)
    return False
def find(text): return next((g for g, l in games().items() if text in l), None)

p = start()
try:
    check('scanned', wait(lambda: len(games()) == 3))
    check('the title the user chose, from the pack', find('Known') is not None)
    zelda, kart = find('Zelda'), find('Mario Kart')
    out = cmd('DETAILS\t' + zelda)
    check('details from the pack, in the language of the user', 'meta_release=1991' in out and 'meta_description=Avventura' in out and 'meta_old' not in out)
    flt = cmd('FILTERS')
    check('years and genres of the scan', all(x in cmd('DETAILS\t' + kart) for x in ('meta_genre=Racing', 'meta_players=1-4')) and flt != '')
    # A sheet put back by hand wins; the tidy at the start takes it in while the library runs.
    open(meta + 'Super Mario World.txt', 'w').write('title=Restored\nmatch=user\n')
    cmd('SCAN')
    check('a restored file wins over the pack', wait(lambda: find('Restored')))
    text = open(meta + 'Super Mario World.txt').read()
    open(meta + 'games.pack', 'a').write(rec('Super Mario World', text)); os.remove(meta + 'Super Mario World.txt')
    cmd('SCAN'); time.sleep(0.5)
    check('taken into the pack: nothing changes', find('Restored') is not None and len(games()) == 3)
    # Refused (busy) while a scan runs: a loaded computer is still on the last one.
    check('delete', wait(lambda: cmd('DELETE\t%s\tCONFIRM' % kart).startswith('OK')))
    check('its sheet goes, the others stay', '-0 Mario Kart\n' in open(meta + 'games.pack').read() and 'meta_release=1991' in cmd('DETAILS\t' + zelda))
finally:
    p.kill()
print('[FAIL] sheets-pack' if fails else '[PASS] library sheets in packs')
sys.exit(1 if fails else 0)
