#!/usr/bin/env python3
"""D-LIBRARYD: nuubos-libraryd in the host sandbox on a small fake library:
scan, collections (create, rename, add, remove, delete; per user, persisted),
play sessions (begin/end, recent, history.tsv), a game's list name
(GAME_NAME: set, kept after a restart, cleared), commands refused without an
active user or with an unknown game."""
# covers: daemon:libraryd:COLLECTION_CREATE daemon:libraryd:COLLECTION_RENAME daemon:libraryd:COLLECTION_ADD daemon:libraryd:COLLECTION_REMOVE daemon:libraryd:COLLECTION_DELETE daemon:libraryd:SESSION_BEGIN daemon:libraryd:SESSION_END daemon:libraryd:SCAN daemon:libraryd:STATUS daemon:libraryd:GAMES daemon:libraryd:GAME_NAME
import os, sys, time
sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'lib'))
import sandbox  # noqa: E402

FAILS = 0
def check(what, cond):
    global FAILS
    print(('ok   ' if cond else 'FAIL ') + what)
    FAILS += 0 if cond else 1

def kv(text, key):
    return [l.split('=', 1)[1] for l in text.splitlines() if l.startswith(key + '=')]

U = '0f0e0d0c-0b0a-4908-8706-050403020100'
d = sandbox.Daemon('libraryd')
lib = '/userdata/users/%s/library' % U
for p in (lib, '/state/users/' + U, '/userdata/roms/snes', '/userdata/roms/nes', '/run/nuubos/user'):
    os.makedirs(d.path(p), exist_ok=True)
open(d.path('/userdata/roms/snes/Mario.sfc'), 'wb').write(b'\0' * 1024)
open(d.path('/userdata/roms/nes/Zelda.nes'), 'wb').write(b'NES\x1a' + b'\0' * 1020)

def wait_scan():
    for _ in range(50):
        if kv(d.cmd('STATUS'), 'scanning') == ['0']:
            return True
        time.sleep(0.1)
    return False

try:
    d.start()
    c = lambda *a, **k: d.cmd('\t'.join(a), **k)
    wait_scan()
    check('no active user: collections and sessions refused', c('COLLECTION_CREATE', 'x').startswith('ERR no active user') and c('SESSION_BEGIN', '0123456789abcdef').startswith('ERR no active user'))
    open(d.path('/run/nuubos/user/active'), 'w').write(U + '\n')
    d.restart()
    c = lambda *a, **k: d.cmd('\t'.join(a), **k)
    wait_scan()
    check('scan: 2 games', kv(c('STATUS'), 'games') == ['2'])
    snes = [l[5:21] for l in c('GAMES', 'system:snes').splitlines() if l.startswith('game=')]
    nes = [l[5:21] for l in c('GAMES', 'system:nes').splitlines() if l.startswith('game=')]
    check('GAMES per system', len(snes) == 1 and len(nes) == 1)
    m, z = snes[0], nes[0]
    r = c('COLLECTION_CREATE', 'Favs QA')
    check('COLLECTION_CREATE -> OK <id>', r.startswith('OK '))
    col = r.split()[1]
    check('empty name refused', c('COLLECTION_CREATE', '').startswith('ERR'))
    check('COLLECTION_ADD x2', c('COLLECTION_ADD', col, m) == 'OK\n' and c('COLLECTION_ADD', col, z) == 'OK\n')
    check('collection lists 2 games', len([l for l in c('GAMES', 'collection:' + col).splitlines() if l.startswith('game=')]) == 2)
    check('COLLECTION_ADD unknown game refused', c('COLLECTION_ADD', col, 'ffffffffffffffff').startswith('ERR'))
    check('COLLECTION_REMOVE', c('COLLECTION_REMOVE', col, z) == 'OK\n' and len([l for l in c('GAMES', 'collection:' + col).splitlines() if l.startswith('game=')]) == 1)
    check('COLLECTION_RENAME', c('COLLECTION_RENAME', col, 'Best QA') == 'OK\n' and any('\tBest QA\t' in x for x in kv(c('STATUS'), 'collection')))
    check('collections persisted per user', 'Best QA' in open(d.path(lib + '/collections.tsv')).read())
    check('SESSION_BEGIN unknown game refused', c('SESSION_BEGIN', 'ffffffffffffffff').startswith('ERR game'))
    check('SESSION_BEGIN', c('SESSION_BEGIN', m) == 'OK\n')
    check('SESSION_END', c('SESSION_END', m) == 'OK\n')
    check('SESSION_END without a session refused', c('SESSION_END', m).startswith('ERR no session'))
    check('game in recent with 1 session', any(r.startswith(m) for r in kv(c('STATUS'), 'recent')))
    check('history.tsv written', m in open(d.path(lib + '/history.tsv')).read())
    titles = lambda: [l.split('\t')[2] for l in c('GAMES', 'system:snes').splitlines() if l.startswith('game=')]
    check('GAME_NAME sets the list title at once', c('GAME_NAME', m, 'Super Mario QA') == 'OK\n' and titles() == ['Super Mario QA'])
    check('GAME_NAME unknown game refused', c('GAME_NAME', 'ffffffffffffffff', 'x').startswith('ERR game'))
    # With a catalog the start scan waits for nuubUI; the scan applies the name.
    open(d.path('/run/nuubos/ui-ready'), 'w').write('')
    d.restart()
    c = lambda *a, **k: d.cmd('\t'.join(a), **k)
    for _ in range(50):
        if titles() == ['Super Mario QA']:
            break
        time.sleep(0.1)
    check('GAME_NAME kept after a restart', titles() == ['Super Mario QA'] and 'list_name=Super Mario QA\n' in c('DETAILS', m))
    check('GAME_NAME cleared: the file name again', c('GAME_NAME', m) == 'OK\n' and titles() == ['Mario'])
    d.restart()
    st = d.cmd('STATUS')
    check('after restart: collection and recent kept', any('\tBest QA\t' in x for x in kv(st, 'collection')) and any(r.startswith(m) for r in kv(st, 'recent')))
    check('COLLECTION_DELETE', d.cmd('COLLECTION_DELETE\t' + col) == 'OK\n' and not kv(d.cmd('STATUS'), 'collection'))
    check('COLLECTION_DELETE unknown refused', d.cmd('COLLECTION_DELETE\tnope').startswith('ERR'))
    check('still running', d.alive())
finally:
    d.stop()
sys.exit(1 if FAILS else 0)
