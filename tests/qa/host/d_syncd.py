#!/usr/bin/env python3
"""D-SYNCD: nuubos-syncd (Syncthing policy, per user) in the host sandbox:
folders, Internet, relays, Wait for Sync After Sleep, folder ids, USE of an
offered folder, all
validated and persisted in the user's nuubos.conf; ENABLE/DISABLE; device
commands check the device id and need Syncthing running (not in the
sandbox: refused cleanly). A running Syncthing is the console's (SYNC-1)."""
# covers: daemon:syncd:*
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'lib'))
import sandbox  # noqa: E402

FAILS = 0
def check(what, cond):
    global FAILS
    print(('ok   ' if cond else 'FAIL ') + what)
    FAILS += 0 if cond else 1

def kv(text, key):
    v = [l.split('=', 1)[1] for l in text.splitlines() if l.startswith(key + '=')]
    return v

U = '0f0e0d0c-0b0a-4908-8706-050403020100'
DEV = 'ABCDEFG-HIJKLMN-OPQRSTU-VWXYZ23-4567ABC-DEFGHIJ-KLMNOPQ-RSTUVWX'
d = sandbox.Daemon('syncd')
os.makedirs(d.path('/run/nuubos/user'), exist_ok=True)
open(d.path('/run/nuubos/user/active'), 'w').write(U + '\n')
for p in ('/userdata/users/' + U, '/state/users/' + U):
    os.makedirs(d.path(p), exist_ok=True)
conf = d.path('/userdata/users/%s/appdata/syncthing/nuubos.conf' % U)
try:
    d.start()
    c = lambda *a, **k: d.cmd('\t'.join(a), **k)
    st = c('STATUS')
    check('STATUS: off, not running, saves folder on by default', kv(st, 'enabled') == ['0'] and kv(st, 'running') == ['0'] and 'saves\t1\t' in st)
    for args in (('FOLDER', 'states', '1'), ('FOLDER', 'roms', '1'), ('INTERNET', '1'), ('RELAYS', '1'), ('WAIT_WAKE', '1'), ('FOLDER_ID', 'screenshots', 'abc-123')):
        r = c(*args)
        check('%s -> OK (%s)' % (' '.join(args), r.strip()), r == 'OK\n')
    st = c('STATUS')
    check('STATUS shows them', 'states\t1\t' in st and 'roms\t1\t' in st and kv(st, 'internet') == ['1'] and kv(st, 'relays') == ['1'] and kv(st, 'wait_wake') == ['1'] and 'folderid=screenshots\tabc-123' in st)
    for args in (('FOLDER', 'qa', '1'), ('FOLDER', 'saves', '7'), ('INTERNET', 'x'), ('WAIT_WAKE', '2'), ('FOLDER_ID', 'library', 'x'), ('FOLDER_ID', 'saves', 'bad\x01id')):
        check('%s refused' % ' '.join(args), c(*args).startswith('ERR'))
    check('FOLDER_ID back to nuubOS\'s own (-)', c('FOLDER_ID', 'screenshots', '-') == 'OK\n')
    check('USE an offered folder as saves', c('USE', 'f1', 'saves') == 'OK\n' and 'folderid=saves\tf1\t1' in c('STATUS'))
    check('USE with a bad kind refused', c('USE', 'f1', 'qa').startswith('ERR'))
    text = open(conf).read()
    check('settings persisted per user', 'INTERNET=1' in text and 'RELAYS=1' in text and 'WAIT_WAKE=1' in text and 'ID_saves=f1' in text and 'FOLDERS=' in text)
    check('ENABLE', c('ENABLE') == 'OK\n')
    key = open(conf).read().split('APIKEY=')[1].split('\n')[0]
    check('API key generated at ENABLE, never in STATUS', len(key) >= 32 and key not in c('STATUS'))
    for cmd in ('ADD', 'IGNORE', 'REMOVE'):
        check('%s with a bad device id refused' % cmd, c(cmd, 'ABC').startswith('ERR device'))
        r = c(cmd, DEV)
        check('%s with a valid id without Syncthing answers cleanly (%s)' % (cmd, r.strip()), r.startswith(('OK', 'ERR not-running', 'ERR syncthing')))
    r = c('DECLINE', 'f1')
    check('DECLINE without Syncthing answers cleanly (%s)' % r.strip(), r.startswith(('OK', 'ERR not-running')))
    check('WAKE without Syncthing: OK, nothing to wait for', c('WAKE') == 'OK\n' and kv(c('STATUS'), 'settling') == ['0'])
    check('SKIP_WAIT', c('SKIP_WAIT') == 'OK\n')
    check('DISABLE', c('DISABLE') == 'OK\n' and kv(c('STATUS'), 'enabled') == ['0'])
    d.restart()
    st = d.cmd('STATUS')
    check('after restart: Internet, relays, folders kept', kv(st, 'internet') == ['1'] and 'states\t1\t' in st and 'folderid=saves\tf1' in st)
    check('SUBSCRIBE first snapshot', 'enabled=' in d.cmd('SUBSCRIBE', timeout=1))
    check('still running', d.alive())
finally:
    d.stop()

# Without an active user every change is refused.
d2 = sandbox.Daemon('syncd')
try:
    d2.start()
    check('no active user: FOLDER refused (no-user)', d2.cmd('FOLDER\tsaves\t1').startswith('ERR no-user'))
finally:
    d2.stop()
sys.exit(1 if FAILS else 0)
