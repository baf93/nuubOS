#!/usr/bin/env python3
# Host test: a system with no emulator on this console has no folder and no
# games in the lists; its folder keeps its meaning (a PSP .iso does not become
# another system's game) and a core or a user emulator brings it back.
# Run: python3 package/nuubos/nuubos-library/tests/systems-off.py
import os, socket, subprocess, sys, tempfile, time

here = os.path.dirname(os.path.abspath(__file__))
src = os.path.join(here, '..', 'src')
t = tempfile.mkdtemp()
run, ud, share, lib = t + '/run', t + '/userdata', t + '/share', t + '/lib'
user = 'aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa'
for d in (run + '/user', ud + '/roms/psp', ud + '/roms/nes', ud + '/users/' + user + '/library',
          share + '/emulation', lib + '/libretro', lib + '/nuubos/standalone'):
    os.makedirs(d, exist_ok=True)
open(share + '/systems.conf', 'w').write(open(src + '/systems.conf').read())
conf = open(here + '/../../nuubos-emulation/src/cores.conf').read()
open(share + '/emulation/cores.conf', 'w').write(conf)
open(run + '/user/active', 'w').write(user + '\n')
open(run + '/ui-ready', 'w').write('')
for f in ('psp/Racer.iso', 'psp/Loose.cso', 'nes/Mario.nes'):
    open(ud + '/roms/' + f, 'w').write('x' * 64)
for core in ('fceumm', 'snes9x'):
    open(lib + '/libretro/%s_libretro.so' % core, 'w').write('')

exe = t + '/libraryd'
subprocess.check_call(['gcc', '-std=c11', '-D_GNU_SOURCE', '-Wall', '-Wextra', '-Werror',
    '-DRUN_ROOT="%s"' % run, '-DUSERDATA_ROOT="%s"' % ud, '-DSHARE_ROOT="%s"' % share, '-DSTATE_ROOT="%s"' % (t + '/state'),
    '-DLIB_ROOT="%s"' % lib, '-DPORTSD="%s/portsd"' % t, src + '/libraryd.c', '-o', exe, '-lpthread'])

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
    while not data.decode().endswith('end=1\n'):
        try:
            chunk = s.recv(65536)
        except socket.timeout:
            break
        if not chunk: break
        data += chunk
    s.close()
    return data.decode()

fails = 0
def check(name, cond):
    global fails
    if not cond:
        print('[FAIL]', name); fails += 1

def scan():
    """Start, wait for the scan: the games of psp, nes and all, the ids off."""
    scans = open(t + '/log').read().count('scan: ') if os.path.exists(t + '/log') else 0
    proc = subprocess.Popen([exe], stderr=open(t + '/log', 'a'))
    try:
        for _ in range(100):
            if open(t + '/log').read().count('scan: ') > scans and 'scanning=0' in cmd('STATUS'):
                break
            time.sleep(0.1)
        count = lambda s: sum(l.startswith('game=') for l in cmd('GAMES\t' + s).splitlines())
        off = open(run + '/systems-off').read().split() if os.path.exists(run + '/systems-off') else []
        return count('system:psp'), count('system:nes'), sum(count('system:' + s) for s in IDS), off
    finally:
        proc.terminate(); proc.wait()

IDS = [l.split('|')[0] for l in open(src + '/systems.conf') if l.strip() and l[0] != '#']
folder = lambda d: os.path.isdir(ud + '/roms/' + d)

psp, nes, total, off = scan()
check('no PSP emulator: no PSP games', psp == 0)
check('nor under another system', total == 1 and nes == 1)
check('off list', 'psp' in off and 'n64' in off and '3ds' in off and 'ports' in off and 'nes' not in off and 'snes' not in off)
check('a system of a shared core is on', 'satellaview' not in off)
check('folders only for what can start', folder('snes') and not folder('n64') and not folder('ports') and not folder('3ds'))
check('the user\'s files stay', os.path.exists(ud + '/roms/psp/Racer.iso'))

# The user's own emulator and a downloaded core bring systems back.
os.makedirs(ud + '/emulators/mine')
open(ud + '/emulators/mine/emulator.conf', 'w').write('NAME=Mine\nSYSTEMS=nds, psp\nEXEC=run.sh\n')
os.makedirs(ud + '/retroarch/cores')
open(ud + '/retroarch/cores/parallel_n64_libretro.so', 'w').write('')
psp, nes, total, off = scan()
check('user emulator: PSP is back', psp == 2 and total == 3)
check('and Nintendo DS, and Nintendo 64', folder('nds') and folder('n64') and not {'nds', 'psp', 'n64'} & set(off))

# Gone again: the games leave the lists, the files stay.
os.remove(ud + '/emulators/mine/emulator.conf')
psp, nes, total, off = scan()
check('emulator removed: PSP off again', psp == 0 and total == 1 and 'psp' in off)

# No core at all (the folder cannot be read): nothing is hidden.
for f in os.listdir(lib + '/libretro'):
    os.remove(lib + '/libretro/' + f)
os.remove(ud + '/retroarch/cores/parallel_n64_libretro.so')
psp, nes, total, off = scan()
check('no core at all: every game stays', psp == 2 and nes == 1 and not off)

# Every system of the registry is known to cores.conf, a bundled emulator or is Ports.
known = {l.split('|')[0] for l in conf.splitlines() if l and l[0] != '#'} | {'ports', '3ds'}
ids = [l.split('|') for l in open(src + '/systems.conf') if l.strip() and l[0] != '#']
lost = [f[0] for f in ids if len(f) < 8 and f[0].strip() not in known]
check('registry systems without an emulator anywhere: %s' % lost, not lost)

if fails:
    print('[FAIL] %d checks' % fails)
    print(open(t + '/log').read())
    sys.exit(1)
print('[PASS] library systems without an emulator')
