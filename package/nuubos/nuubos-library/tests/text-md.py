#!/usr/bin/env python3
# Host test: ".md" is the Mega Drive extension and Markdown's. Text files
# (a README.md, the notes of a port in a copied ports folder on SD2:
# "ports.rocknix/apotris/apotris.md", Discord 2026-12-09) are no games;
# real cartridges, in the system folder or loose, still are. Entries an
# older libraryd catalogued for text files go at the next scan.
# Run: python3 package/nuubos/nuubos-library/tests/text-md.py
import os, socket, subprocess, sys, tempfile, time

here = os.path.dirname(os.path.abspath(__file__))
src = os.path.join(here, '..', 'src')
t = tempfile.mkdtemp()
run, ud, share = t + '/run', t + '/userdata', t + '/share'
user = 'aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa'
for d in (run + '/user', share, ud + '/users/' + user + '/library', ud + '/roms/megadrive', ud + '/roms/Misc',
          ud + '/roms/ports.rocknix/apotris'):
    os.makedirs(d, exist_ok=True)
open(share + '/systems.conf', 'w').write(open(src + '/systems.conf').read())
open(run + '/user/active', 'w').write(user + '\n')
# 68000 vector table (zero bytes) + the cartridge header at 0x100.
rom = b'\x00\xff\xfe\x00\x00\x00\x02\x00' * 32 + b'SEGA MEGA DRIVE ' + b'\x00' * 240
for f in ('megadrive/Sonic.md', 'Misc/Loose Cart.md'):
    open(ud + '/roms/' + f, 'wb').write(rom)
open(ud + '/roms/megadrive/README.md', 'w').write('# Mega Drive\n\nPut your games here.\n')
open(ud + '/roms/ports.rocknix/apotris/apotris.md', 'w').write('Apotris\n=======\n\n- Controls: D-pad\r\n\tTab ok\n')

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
        txt = data.decode()
        if txt.endswith('end=1\n') or (not txt.startswith(('game=', 'user=')) and txt.endswith('\n')):
            break
    s.close()
    return data.decode()

fails = 0
def check(name, cond):
    global fails
    if not cond:
        print('[FAIL]', name); fails += 1

def catalog_mentions(word):
    for root, _, files in os.walk(ud):
        for f in files:
            p = os.path.join(root, f)
            if '/roms/' not in p and word in open(p, errors='replace').read():
                return True
    return False

def run_scan(binary):
    # With a catalog the start scan waits for nuubUI (boot-scan.py).
    open(run + '/ui-ready', 'w').write('')
    scans = open(t + '/log').read().count('scan: ') if os.path.exists(t + '/log') else 0
    proc = subprocess.Popen([binary], stderr=open(t + '/log', 'a'))
    try:
        for _ in range(100):
            if open(t + '/log').read().count('scan: ') > scans and 'scanning=0' in cmd('STATUS'):
                break
            time.sleep(0.1)
        return sorted(l.split('\t')[1] for l in cmd('GAMES\tsystem:megadrive').splitlines() if l.startswith('game='))
    finally:
        proc.terminate()
        proc.wait()

# The libraryd of 30e8a11 lists the text files as Mega Drive games.
old_src = t + '/libraryd-old.c'
old = subprocess.run(['git', 'show', '30e8a11:package/nuubos/nuubos-library/src/libraryd.c'], cwd=here,
                     capture_output=True, text=True).stdout
stale = False
if old and 'text_document' not in old:
    open(old_src, 'w').write(old)
    subprocess.check_call(['gcc', '-std=c11', '-D_GNU_SOURCE', '-w',
        '-DRUN_ROOT="%s"' % run, '-DUSERDATA_ROOT="%s"' % ud, '-DSHARE_ROOT="%s"' % share,
        '-DSTATE_ROOT="%s"' % (t + '/state'), old_src, '-o', t + '/libraryd-old', '-lpthread'])
    stale = len(run_scan(t + '/libraryd-old')) == 4
md = run_scan(exe)
check('only the two cartridges, in their folder and loose', len(md) == 2)
if stale:
    check('negative control: the old catalog listed the text files', True)
check('stale text entries dropped, not kept unavailable', not catalog_mentions('README') and not catalog_mentions('apotris'))
if fails:
    print('[FAIL] %d checks' % fails)
    print(open(t + '/log').read())
    sys.exit(1)
print('[PASS] library text .md%s' % ('' if stale else ' (no old catalog)'))
