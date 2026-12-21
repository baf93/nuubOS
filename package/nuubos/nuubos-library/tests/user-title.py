#!/usr/bin/env python3
# Host test: the game list shows the scraped title instead of the file name
# for arcade systems (short set names) and for a game the user identified:
# a search name (Advanced Search, "search=") or an accepted match
# ("match=user"). Other games keep their file name, which may be a localized
# title (Discord 2026-12-10: "Ace Attorney 1.gba" found as "Phoenix Wright -
# Ace Attorney" kept its file name in the list, even after a restart).
# Clearing the search name brings the file name back at the next scan.
# A list name the user gives the game (GAME_NAME) wins over both.
# Run: python3 package/nuubos/nuubos-library/tests/user-title.py
import os, socket, subprocess, sys, tempfile, time

here = os.path.dirname(os.path.abspath(__file__))
src = os.path.join(here, '..', 'src')
t = tempfile.mkdtemp()
run, ud, share = t + '/run', t + '/userdata', t + '/share'
user = 'aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa'
meta = ud + '/library/metadata'
for d in (run + '/user', share, ud + '/users/' + user + '/library', ud + '/roms/gba', ud + '/roms/arcade', ud + '/roms/cps2',
          ud + '/roms/pico8', ud + '/roms/j2me', meta + '/gba', meta + '/arcade', meta + '/cps2', meta + '/pico8', meta + '/j2me'):
    os.makedirs(d, exist_ok=True)
open(share + '/systems.conf', 'w').write(open(src + '/systems.conf').read())
open(run + '/user/active', 'w').write(user + '\n')
for f in ('gba/Ace Attorney 1.gba', 'gba/Il Re Leone.gba', 'gba/Picked.gba', 'arcade/samsho2.zip', 'cps2/sfa3.zip',
          'pico8/10022.p8.png',
          'j2me/Nowhere_J2ME_EN_v020000.jar'):
    open(ud + '/roms/' + f, 'wb').write(b'\x00' * 1024)
HEAD = '# nuubOS game metadata (provider-neutral)\nprovider=screenscraper\n'
SEARCHED = HEAD + 'match=auto\nsearch=phoenix wright - ace attorney\ntitle=Phoenix Wright - Ace Attorney\n'
open(meta + '/gba/Ace Attorney 1.txt', 'w').write(SEARCHED)
open(meta + '/gba/Il Re Leone.txt', 'w').write(HEAD + 'match=auto\ntitle=The Lion King\n')
open(meta + '/gba/Picked.txt', 'w').write(HEAD + 'match=user\ntitle=Picked Title\n')
open(meta + '/arcade/samsho2.txt', 'w').write(HEAD + 'match=auto\ntitle=Samurai Shodown II\n')
# CPS-1/2/3 are set names too (Discord crathiin 2026-11-13).
open(meta + '/cps2/sfa3.txt', 'w').write(HEAD + 'match=auto\ntitle=Street Fighter Alpha 3\n')
open(meta + '/pico8/10022.p8.txt', 'w').write(HEAD + 'match=auto\ntitle=Hug Arena\n')
open(meta + '/j2me/Nowhere_J2ME_EN_v020000.txt', 'w').write(HEAD + 'match=auto\ntitle=Nowhere\n')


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
        for system in ('gba', 'arcade', 'cps2', 'pico8', 'j2me'):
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
check('PICO-8: the scraped title, not the cart id', 'Hug Arena' in got and '10022' not in got)
check('J2ME: the scraped title, not the file name', 'Nowhere' in got and 'Nowhere J2ME EN v020000' not in got)
# The user clears the search name: the next scan brings the file name back.
open(meta + '/gba/Ace Attorney 1.txt', 'w').write(HEAD + 'match=auto\ntitle=Phoenix Wright - Ace Attorney\n')
got = titles(exe)
check('search cleared: the file name again', 'Ace Attorney 1' in got and 'Phoenix Wright - Ace Attorney' not in got)
if control is not None:
    check('negative control: the old libraryd kept the file name', 'Ace Attorney 1' in control)


# A list name of the user's own (GAME_NAME, Discord TraceFractal 2026-12-10):
# it wins over the file name and the scraped title, at once and after a
# restart, survives a scrape (its own .name file) and goes away when cleared.
def start():
    open(run + '/ui-ready', 'w').write('')
    scans = open(t + '/log').read().count('scan: ')
    proc = subprocess.Popen([exe], stderr=open(t + '/log', 'a'))
    for _ in range(100):
        if open(t + '/log').read().count('scan: ') > scans and 'scanning=0' in cmd('STATUS'):
            break
        time.sleep(0.1)
    return proc


def ids():
    out = {}
    for system in ('gba', 'arcade'):
        for l in cmd('GAMES\tsystem:' + system).splitlines():
            if l.startswith('game='):
                f = l[5:].split('\t')
                out[f[2]] = f[0]
    return out


proc = start()
try:
    by = ids()
    leone, samsho = by.get('Il Re Leone'), by.get('Samurai Shodown II')
    check('GAME_NAME: ids found', leone and samsho)
    check('GAME_NAME: stored', cmd('GAME_NAME\t%s\tRe Leone (mio)' % leone).startswith('OK'))
    check('GAME_NAME: the list shows it at once', 'Re Leone (mio)' in ids())
    check('GAME_NAME: on disk in its own file', open(meta + '/gba/Il Re Leone.name').read() == 'Re Leone (mio)\n')
    d = cmd('DETAILS\t' + leone)
    check('GAME_NAME: DETAILS lists it', 'list_name=Re Leone (mio)\n' in d)
    check('GAME_NAME: DETAILS keeps the scraped title', 'meta_title=The Lion King\n' in d)
    check('GAME_NAME: beats an arcade scraped title', cmd('GAME_NAME\t%s\t  SamSho 2  ' % samsho).startswith('OK')
          and 'SamSho 2' in ids() and 'Samurai Shodown II' not in ids())
    check('GAME_NAME: unknown game', cmd('GAME_NAME\tffffffffffffffff\tX').startswith('ERR game'))
    check('GAME_NAME: a tab is refused', cmd('GAME_NAME\t%s\ta\tb' % leone).startswith('ERR args'))
finally:
    proc.terminate(); proc.wait()
# A scrape rewrites the .txt; the list name stays, also after a restart.
open(meta + '/gba/Il Re Leone.txt', 'w').write(HEAD + 'match=user\ntitle=The Lion King 2\n')
proc = start()
try:
    got = ids()
    check('GAME_NAME: kept after a restart and a scrape', 'Re Leone (mio)' in got and 'The Lion King 2' not in got)
    check('GAME_NAME: cleared', cmd('GAME_NAME\t%s' % leone).startswith('OK') and cmd('GAME_NAME\t%s\t' % samsho).startswith('OK'))
    got = ids()
    check('GAME_NAME: cleared -> the automatic title at once', 'The Lion King 2' in got and 'Samurai Shodown II' in got
          and not os.path.exists(meta + '/gba/Il Re Leone.name'))
finally:
    proc.terminate(); proc.wait()
if fails:
    print('[FAIL] %d checks' % fails)
    print(open(t + '/log').read())
    sys.exit(1)
print('[PASS] library user titles%s' % ('' if control is not None else ' (no old libraryd)'))
