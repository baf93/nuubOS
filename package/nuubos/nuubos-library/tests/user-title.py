#!/usr/bin/env python3
# Host test: the game list shows the scraped title instead of the file name
# for arcade systems (short set names) and for a game the user identified:
# a search name (Advanced Search, "search=") or an accepted match
# ("match=user"). Other games keep their file name, which may be a localized
# title (Discord 2026-12-10: "Ace Attorney 1.gba" found as "Phoenix Wright -
# Ace Attorney" kept its file name in the list, even after a restart).
# Clearing the search name brings the file name back at the next scan.
# Run: python3 package/nuubos/nuubos-library/tests/user-title.py
import os, socket, subprocess, sys, tempfile, time

here = os.path.dirname(os.path.abspath(__file__))
src = os.path.join(here, '..', 'src')
t = tempfile.mkdtemp()
run, ud, share = t + '/run', t + '/userdata', t + '/share'
user = 'aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa'
meta = ud + '/library/metadata'
for d in (run + '/user', share, ud + '/users/' + user + '/library', ud + '/roms/gba', ud + '/roms/arcade', ud + '/roms/cps2',
          meta + '/gba', meta + '/arcade', meta + '/cps2'):
    os.makedirs(d, exist_ok=True)
open(share + '/systems.conf', 'w').write(open(src + '/systems.conf').read())
open(run + '/user/active', 'w').write(user + '\n')
for f in ('gba/Ace Attorney 1.gba', 'gba/Il Re Leone.gba', 'gba/Picked.gba', 'arcade/samsho2.zip', 'cps2/sfa3.zip'):
    open(ud + '/roms/' + f, 'wb').write(b'\x00' * 1024)
HEAD = '# nuubOS game metadata (provider-neutral)\nprovider=screenscraper\n'
SEARCHED = HEAD + 'match=auto\nsearch=phoenix wright - ace attorney\ntitle=Phoenix Wright - Ace Attorney\n'
open(meta + '/gba/Ace Attorney 1.txt', 'w').write(SEARCHED)
open(meta + '/gba/Il Re Leone.txt', 'w').write(HEAD + 'match=auto\ntitle=The Lion King\n')
open(meta + '/gba/Picked.txt', 'w').write(HEAD + 'match=user\ntitle=Picked Title\n')
open(meta + '/arcade/samsho2.txt', 'w').write(HEAD + 'match=auto\ntitle=Samurai Shodown II\n')
# CPS-1/2/3 are set names too (Discord crathiin 2026-11-13).
open(meta + '/cps2/sfa3.txt', 'w').write(HEAD + 'match=auto\ntitle=Street Fighter Alpha 3\n')


def build(source, exe, flags):
    subprocess.check_call(['gcc', '-std=c11', '-D_GNU_SOURCE'] + flags + [
        '-DRUN_ROOT="%s"' % run, '-DUSERDATA_ROOT="%s"' % ud, '-DSHARE_ROOT="%s"' % share,
        '-DSTATE_ROOT="%s"' % (t + '/state'), source, '-o', exe, '-lpthread'])


exe = t + '/libraryd'
build(src + '/libraryd.c', exe, ['-Wall', '-Wextra', '-Werror'])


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


def titles(binary):
    # With a catalog the start scan waits for nuubUI (boot-scan.py).
    open(run + '/ui-ready', 'w').write('')
    scans = open(t + '/log').read().count('scan: ') if os.path.exists(t + '/log') else 0
    proc = subprocess.Popen([binary], stderr=open(t + '/log', 'a'))
    try:
        for _ in range(100):
            if open(t + '/log').read().count('scan: ') > scans and 'scanning=0' in cmd('STATUS'):
                break
            time.sleep(0.1)
        out = {}
        for system in ('gba', 'arcade', 'cps2'):
            for l in cmd('GAMES\tsystem:' + system).splitlines():
                if l.startswith('game='):
                    f = l.split('\t')
                    out[f[3].rsplit('/', 1)[-1] if f[3] else f[2]] = f[2]
        return set(out.values())
    finally:
        proc.terminate()
        proc.wait()


# The libraryd of 408fca3 keeps the file name of a searched game.
old = subprocess.run(['git', 'show', '408fca3:package/nuubos/nuubos-library/src/libraryd.c'], cwd=here,
                     capture_output=True, text=True).stdout
control = None
if old and 'user_named' not in old:
    open(t + '/libraryd-old.c', 'w').write(old)
    build(t + '/libraryd-old.c', t + '/libraryd-old', ['-w'])
    control = titles(t + '/libraryd-old')

got = titles(exe)
check('searched game: the found title', 'Phoenix Wright - Ace Attorney' in got and 'Ace Attorney 1' not in got)
check('accepted match: the found title', 'Picked Title' in got)
check('automatic match: the file name stays', 'Il Re Leone' in got and 'The Lion King' not in got)
check('arcade: the scraped title, as before', 'Samurai Shodown II' in got)
check('CPS-2: the scraped title, not the set name', 'Street Fighter Alpha 3' in got and 'sfa3' not in got)
# The user clears the search name: the next scan brings the file name back.
open(meta + '/gba/Ace Attorney 1.txt', 'w').write(HEAD + 'match=auto\ntitle=Phoenix Wright - Ace Attorney\n')
got = titles(exe)
check('search cleared: the file name again', 'Ace Attorney 1' in got and 'Phoenix Wright - Ace Attorney' not in got)
if control is not None:
    check('negative control: the old libraryd kept the file name', 'Ace Attorney 1' in control)
if fails:
    print('[FAIL] %d checks' % fails)
    print(open(t + '/log').read())
    sys.exit(1)
print('[PASS] library user titles%s' % ('' if control is not None else ' (no old libraryd)'))
