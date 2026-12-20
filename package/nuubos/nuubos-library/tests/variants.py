#!/usr/bin/env python3
# Host test: regional and hack folders (open-items 4.15). roms/famicom and
# roms/snesh are the NES's and SNES's games: one section by default, their
# own sections with SEPARATE_VARIANTS 1. A game keeps its id either way
# (hashed with the parent system), so history and states never move.
# covers: daemon:libraryd:SEPARATE_VARIANTS
# The variant systems are left out of COV-1's inventory: this test covers them.
# Run: python3 package/nuubos/nuubos-library/tests/variants.py
import os, socket, subprocess, sys, tempfile, time

here = os.path.dirname(os.path.abspath(__file__))
src = os.path.join(here, '..', 'src')
t = tempfile.mkdtemp()
run, ud, share = t + '/run', t + '/userdata', t + '/share'
user = 'aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa'
for d in (run + '/user', ud + '/roms/nes', ud + '/roms/famicom', ud + '/roms/snes', ud + '/roms/snesh', ud + '/roms/SNES Hacks', ud + '/roms/Misc', share,
          ud + '/users/' + user + '/library'):
    os.makedirs(d, exist_ok=True)
open(share + '/systems.conf', 'w').write(open(src + '/systems.conf').read())
open(run + '/user/active', 'w').write(user + '\n')
for f in ('nes/Alpha.nes', 'famicom/Beta.nes', 'snes/Gamma.sfc', 'snesh/Delta.sfc', 'SNES Hacks/Epsilon.sfc',
          'Misc/Zeta.nes'):
    open(ud + '/roms/' + f, 'w').write('x' * 64)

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

fails = 0
def check(name, cond):
    global fails
    if not cond:
        print('[FAIL]', name); fails += 1

def games(system):
    # {title: (id, system field)}
    out = {}
    for l in cmd('GAMES\tsystem:' + system).splitlines():
        if l.startswith('game='):
            f = l[5:].split('\t')
            out[f[2]] = (f[0], f[1])
    return out

def run_scan(binary):
    # With a catalog the start scan waits for nuubUI (boot-scan.py).
    open(run + '/ui-ready', 'w').write('')
    scans = open(t + '/log').read().count('scan: ') if os.path.exists(t + '/log') else 0
    proc = subprocess.Popen([binary], stderr=open(t + '/log', 'a'))
    for _ in range(100):
        if open(t + '/log').read().count('scan: ') > scans and 'scanning=0' in cmd('STATUS'):
            break
        time.sleep(0.1)
    return proc


proc = run_scan(exe)
try:
    nes, snes = games('nes'), games('snes')
    check('merged by default', sorted(nes) == ['Alpha', 'Beta', 'Zeta'] and sorted(snes) == ['Delta', 'Epsilon', 'Gamma'])
    check('variant games report the parent system', all(v[1] == 'nes' for v in nes.values()))
    check('setting off in the snapshot', 'separate_variants=0' in cmd('STATUS'))
    systems = cmd('SYSTEMS')
    check('variants not in SYSTEMS', 'system=nes\t' in systems and 'system=famicom\t' not in systems
          and 'system=snesh\t' not in systems)
    ids = {k: v[0] for k, v in list(nes.items()) + list(snes.items())}

    check('separate on', cmd('SEPARATE_VARIANTS\t1').startswith('OK') and 'separate_variants=1' in cmd('STATUS'))
    nes, fc, snes, hacks = games('nes'), games('famicom'), games('snes'), games('snesh')
    check('own sections (a loose file stays the parent\'s)', sorted(nes) == ['Alpha', 'Zeta'] and sorted(fc) == ['Beta'] and sorted(snes) == ['Gamma']
          and sorted(hacks) == ['Delta', 'Epsilon'])
    order = [l.split('\t')[0][7:] for l in cmd('STATUS').splitlines() if l.startswith('system=')]
    check('variant sections after their parent', order == ['nes', 'famicom', 'snes', 'snesh'])
    check('ids kept when separate', fc['Beta'][0] == ids['Beta'] and hacks['Delta'][0] == ids['Delta'])
    check('setting saved', 'SEPARATE_VARIANTS=1\n' in open(t + '/state/config/nuubos-library.conf').read())
    check('bad value refused', cmd('SEPARATE_VARIANTS\t2').startswith('ERR'))
finally:
    proc.terminate(); proc.wait()

# The catalog comes back in the saved sections after a restart.
proc = run_scan(exe)
try:
    check('sections after a restart', sorted(games('famicom')) == ['Beta'] and sorted(games('nes')) == ['Alpha', 'Zeta'])
    check('separate off', cmd('SEPARATE_VARIANTS\t0').startswith('OK'))
    nes = games('nes')
    check('merged again, same ids', sorted(nes) == ['Alpha', 'Beta', 'Zeta'] and nes['Beta'][0] == ids['Beta'])
finally:
    proc.terminate(); proc.wait()

if fails:
    print('[FAIL] %d checks' % fails)
    print(open(t + '/log').read())
    sys.exit(1)
print('[PASS] library regional and hack folders')
