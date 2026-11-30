#!/usr/bin/env python3
"""D-USERSD: nuubos-usersd functional test in the host sandbox (profiles:
create, rename, avatar, default, login mode, activate, switch request,
delete rules, setup completion, avatars). The folder rebind it asks for
(S05nuubos-storage user-switch) is a fake here: the real one runs on the
console at every QA profile switch."""
# covers: daemon:usersd:*
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'lib'))
import sandbox  # noqa: E402

FAILS = 0
def check(what, cond):
    global FAILS
    print(('ok   ' if cond else 'FAIL ') + what)
    FAILS += 0 if cond else 1

def kv(text, key):
    return [l.split('=', 1)[1] for l in text.splitlines() if l.startswith(key + '=')]

d = sandbox.Daemon('usersd', fakes={'/etc/init.d/S05nuubos-storage': 'exit 0'})
try:
    d.start()
    c = d.cmd
    st = c('STATUS')
    check('empty: count=0, no active user', kv(st, 'count') == ['0'] and kv(st, 'active') == [''])
    check('COMPLETE_SETUP without users refused', c('COMPLETE_SETUP').startswith('ERR no users'))
    ra, rb = c('CREATE\tAda'), c('CREATE\tBob')
    check('CREATE answers OK <id>', ra.startswith('OK ') and rb.startswith('OK '))
    a, b = ra.split()[1], rb.split()[1]
    check('profile folder created', os.path.isdir(d.path('/state/users/' + a)))
    check('two users listed', len(kv(c('STATUS'), 'user')) == 2)
    check('ACTIVATE', c('ACTIVATE\t' + a) == 'OK\n')
    st = c('STATUS')
    check('active and last_user follow', kv(st, 'active') == [a] and kv(st, 'last_user') == [a])
    check('active file written', open(d.path('/run/nuubos/user/active')).read().strip() == a)
    check('ACTIVATE asked for the folder rebind', any('S05nuubos-storage user-switch' in l for l in d.fake_calls()))
    check('ACTIVATE of an unknown id refused', c('ACTIVATE\tnot-a-user').startswith('ERR'))
    check('SET_NAME', c('SET_NAME\t%s\tAda L' % a) == 'OK\n' and any('\tAda L\t' in u for u in kv(c('STATUS'), 'user')))
    check('SET_AVATAR', c('SET_AVATAR\t%s\tbuiltin:05' % a) == 'OK\n' and any('builtin:05' in u for u in kv(c('STATUS'), 'user')))
    check('SET_DEFAULT', c('SET_DEFAULT\t' + b) == 'OK\n' and kv(c('STATUS'), 'default_user') == [b])
    check('SET_DEFAULT of an unknown id refused', c('SET_DEFAULT\tnobody').startswith('ERR'))
    check('SET_LOGIN_MODE default', c('SET_LOGIN_MODE\tdefault') == 'OK\n' and kv(c('STATUS'), 'login_mode') == ['default'])
    check('SET_LOGIN_MODE bad value refused', c('SET_LOGIN_MODE\tqa').startswith('ERR'))
    check('REQUEST_SWITCH', c('REQUEST_SWITCH') == 'OK\n' and kv(c('STATUS'), 'switch_requested') == ['1'])
    check('CANCEL_SWITCH', c('CANCEL_SWITCH') == 'OK\n' and kv(c('STATUS'), 'switch_requested') == ['0'])
    av = c('LIST_AVATARS\t' + a)
    check('LIST_AVATARS lists the image avatars', av.count('avatar=') >= 5)
    check('DELETE needs CONFIRM', c('DELETE\t' + b).startswith('ERR'))
    check('DELETE of the active user refused', c('DELETE\t%s\tCONFIRM' % a).startswith('ERR active'))
    check('DELETE', c('DELETE\t%s\tCONFIRM' % b) == 'OK\n' and not os.path.exists(d.path('/state/users/' + b)))
    check('default moves to the remaining user', kv(c('STATUS'), 'default_user') == [a])
    check('DELETE of the last user refused', c('ACTIVATE\t' + a) and c('DELETE\t%s\tCONFIRM' % a).startswith('ERR'))
    check('COMPLETE_SETUP', c('COMPLETE_SETUP') == 'OK\n' and kv(c('STATUS'), 'setup_complete') == ['1'])
    s2 = c('SUBSCRIBE', timeout=1)
    check('SUBSCRIBE sends a first snapshot', 'count=1' in s2)
    check('unknown command answered', c('QA_NOPE').startswith('ERR unknown'))
    check('still running', d.alive())
finally:
    d.stop()
sys.exit(1 if FAILS else 0)
