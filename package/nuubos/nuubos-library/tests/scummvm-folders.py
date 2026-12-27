#!/usr/bin/env python3
# Host test: ScummVM games copied as plain folders into roms/scummvm
# (Discord KakkoWojtylla 2026-12: nothing was listed). The scan gives each
# one an empty "<Game>/<Game>.scummvm"; lists made by hand stay as they are
# and Delete Game removes the folder, or the next scan would list it again.
# Run: python3 package/nuubos/nuubos-library/tests/scummvm-folders.py
import os, socket, subprocess, sys, tempfile, time

here = os.path.dirname(os.path.abspath(__file__))
src = os.path.join(here, '..', 'src')
user = 'aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa'
fails = 0
def check(name, cond):
    global fails
    if not cond:
        print('[FAIL]', name); fails += 1

def w(p, data=''):
    os.makedirs(os.path.dirname(p), exist_ok=True)
    open(p, 'w').write(data)

class Daemon:
    def __init__(self, files):
        self.t = t = tempfile.mkdtemp()
        self.roms = t + '/userdata/roms'
        for f in files:
            w(self.roms + '/' + f, files[f])
        w(t + '/share/systems.conf', open(src + '/systems.conf').read())
        w(t + '/run/user/active', user + '\n')
        subprocess.check_call(['gcc', '-std=c11', '-D_GNU_SOURCE', '-Wall', '-Wextra', '-Werror',
            '-DRUN_ROOT="%s/run"' % t, '-DUSERDATA_ROOT="%s/userdata"' % t, '-DSHARE_ROOT="%s/share"' % t,
            '-DSTATE_ROOT="%s/state"' % t, src + '/libraryd.c', '-o', t + '/libraryd', '-lpthread'])
        self.p = subprocess.Popen([t + '/libraryd'], stderr=open(t + '/log', 'w'))
    def cmd(self, line):
        for _ in range(50):
            s = socket.socket(socket.AF_UNIX)
            try:
                s.connect(self.t + '/run/libraryd.sock'); break
            except OSError:
                s.close(); time.sleep(0.1)
        s.sendall((line + '\n').encode()); s.settimeout(0.5)
        data = b''
        while True:
            try: chunk = s.recv(65536)
            except socket.timeout: break
            if not chunk: break
            data += chunk
        s.close()
        return data.decode()
    def games(self):
        return {l[5:].split('\t')[2]: l[5:].split('\t')[0]
                for l in self.cmd('GAMES\tsystem:scummvm').splitlines() if l.startswith('game=')}
    def settle(self, want):
        for _ in range(50):
            if sorted(self.games()) == want and 'scanning=0' in self.cmd('STATUS'): return True
            time.sleep(0.1)
        print('  listed:', sorted(self.games())); return False

a = Daemon({
    'scummvm/Monkey Island/MONKEY.000': 'x', 'scummvm/Monkey Island/MONKEY.001': 'x',
    'scummvm/Monkey Island/DOS/INSTALL.EXE': 'x',       # "DOS" is no system in there
    'scummvm/LucasArts/Loom/000.LFL': 'x',               # a folder of folders
    'scummvm/Mine/mine.dat': 'x', 'scummvm/Mine/queen.scummvm': 'queen\n',
    'scummvm/images/Loom.png': 'x',
    'dos/Quake/QUAKE.EXE': 'x'})
b = Daemon({'scummvm/tentacle/TENTACLE.000': 'x', 'scummvm/Day of the Tentacle.scummvm': 'tentacle\n'})
try:
    check('folders listed by their name', a.settle(['Loom', 'Monkey Island', 'queen']))
    e = a.roms + '/scummvm/Monkey Island/Monkey Island.scummvm'
    check('an empty entry in the folder', os.path.isfile(e) and os.path.getsize(e) == 0)
    check('nothing added beside an entry, in images or in other systems',
          sorted(os.listdir(a.roms + '/scummvm/Mine')) == ['mine.dat', 'queen.scummvm'] and
          os.listdir(a.roms + '/scummvm/images') == ['Loom.png'] and os.listdir(a.roms + '/dos/Quake') == ['QUAKE.EXE'])
    check('no DOS game out of a ScummVM folder', 'INSTALL' not in a.cmd('GAMES\tsystem:dos'))
    gid = a.games().get('Monkey Island', '')
    check('details: the folder goes with the game', '\nfolder=1\n' in a.cmd('DETAILS\t' + gid))
    a.cmd('DELETE\t' + gid + '\tCONFIRM')
    a.cmd('SCAN'); time.sleep(0.5)
    check('deleted for good', a.settle(['Loom', 'queen']) and not os.path.exists(a.roms + '/scummvm/Monkey Island'))
    check('the list made by hand is kept', b.settle(['Day of the Tentacle']) and
          os.listdir(b.roms + '/scummvm/tentacle') == ['TENTACLE.000'])
finally:
    for d in (a, b):
        d.p.terminate(); d.p.wait()
if fails:
    print(open(a.t + '/log').read())
    sys.exit(1)
print('[PASS] scummvm-folders')
