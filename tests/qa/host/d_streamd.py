#!/usr/bin/env python3
"""D-STREAMD: nuubos-streamd (Moonlight / Steam Link) in the host sandbox:
settings per user (validated, persisted, reloaded), saved hosts, discovery,
pairing/apps/launch/wake refused cleanly for an unreachable host, stream
commands without a stream, Steam Link jobs without network, pre-power."""
# covers: daemon:streamd:*
import os, sys, time
sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'lib'))
import sandbox  # noqa: E402

FAILS = 0
def check(what, cond):
    global FAILS
    print(('ok   ' if cond else 'FAIL ') + what)
    FAILS += 0 if cond else 1

def kv(text, key):
    v = [l.split('=', 1)[1] for l in text.splitlines() if l.startswith(key + '=')]
    return v[0] if v else None

U = '0f0e0d0c-0b0a-4908-8706-050403020100'
def make():
    d = sandbox.Daemon('streamd')
    os.makedirs(d.path('/run/nuubos/user'), exist_ok=True)
    open(d.path('/run/nuubos/user/active'), 'w').write(U + '\n')
    for p in ('/userdata/users/' + U, '/state/users/' + U):
        os.makedirs(d.path(p), exist_ok=True)
    return d

d = make()
try:
    d.start()
    c = lambda *a, **k: d.cmd('\t'.join(a), **k)
    st = c('STATUS')
    check('STATUS idle with the defaults', kv(st, 'state') == 'idle' and kv(st, 'fps') == '60' and kv(st, 'user') == '1')
    sets = [('resolution', '720p'), ('fps', '30'), ('codec', 'hevc'), ('bitrate', '20000'), ('audio', '5.1'),
            ('local_audio', '1'), ('optimize', '0'), ('quit_app', '1')]
    for k, v in sets:
        r = c('SET', k, v)
        check('SET %s %s -> OK (%s)' % (k, v, r.strip()), r == 'OK\n')
    st = c('STATUS')
    for k, v in sets:
        check('STATUS shows %s=%s' % (k, v), kv(st, k) == v)
    for k, v in [('fps', '45'), ('bitrate', '999999'), ('codec', 'qa'), ('resolution', '1x1')]:
        check('SET %s %s refused' % (k, v), c('SET', k, v).startswith('ERR'))
    conf = d.path('/userdata/users/%s/appdata/moonlight/settings.conf' % U)
    check('settings saved per user', os.path.exists(conf) and 'FPS=30' in open(conf).read())
    check('SET without a user value refused', c('SET', 'fps').startswith('ERR'))
    r = c('ADD', '10.255.255.1', timeout=8)
    check('ADD a host -> OK <id> (%s)' % r.strip(), r.startswith('OK '))
    hid = r.split()[1] if r.startswith('OK ') else 'x'
    check('ADD a bad address refused', c('ADD', 'bad host!').startswith('ERR address') and c('ADD', '-x').startswith('ERR address'))
    check('host listed in STATUS', hid in c('STATUS'))
    hosts = d.path('/userdata/users/%s/appdata/moonlight/hosts.conf' % U)
    check('hosts saved per user', os.path.exists(hosts) and '10.255.255.1' in open(hosts).read())
    check('REFRESH', c('REFRESH', timeout=8) == 'OK\n')
    check('DISCOVER answers (no network in the sandbox: mDNS itself is tested on the console)', c('DISCOVER') == 'OK\n')
    for cmd in (['PAIR', hid], ['APPS', hid], ['LAUNCH', hid, '1'], ['WAKE', hid]):
        r = c(*cmd, timeout=8)
        check('%s on an unreachable host answers (%s)' % (cmd[0], r.strip()[:40]), r.startswith(('OK', 'ERR')) and d.alive())
    check('PAIR_CANCEL', c('PAIR_CANCEL') == 'OK\n')
    for cmd in ('STATS', 'QUIT', 'BUTTON'):
        check('%s without a stream refused' % cmd, c(cmd, 'A').startswith('ERR') or c(cmd).startswith('ERR'))
    check('SUBSCRIBE_STATS', c('SUBSCRIBE_STATS') == 'OK\n')
    check('SUBSCRIBE first snapshot', 'state=idle' in d.cmd('SUBSCRIBE', timeout=1))
    check('REMOVE an unknown host refused', c('REMOVE', 'nope').startswith('ERR host'))
    check('REMOVE', c('REMOVE', hid) == 'OK\n' and hid not in c('STATUS'))
    # Steam Link without network: the jobs answer and fail cleanly.
    check('STEAMLINK_LAUNCH without Steam Link refused', c('STEAMLINK_LAUNCH').startswith('ERR unavailable'))
    check('STEAMLINK_ROLLBACK without a previous version refused', c('STEAMLINK_ROLLBACK').startswith('ERR'))
    check('STEAMLINK_AUTO_UPDATE 0', c('STEAMLINK_AUTO_UPDATE', '0') == 'OK\n' and kv(c('STATUS'), 'steamlink_auto_update') == '0')
    check('STEAMLINK_CHECK', c('STEAMLINK_CHECK') == 'OK\n')
    check('STEAMLINK_CANCEL', c('STEAMLINK_CANCEL') == 'OK\n')
    r = c('STEAMLINK_INSTALL')
    check('STEAMLINK_INSTALL answers (%s)' % r.strip(), r.startswith(('OK', 'ERR')))
    # The install that just failed may still be closing.
    r = c('STEAMLINK_REMOVE')
    for _ in range(20):
        if r == 'OK\n':
            break
        time.sleep(0.2)
        r = c('STEAMLINK_REMOVE')
    check('STEAMLINK_REMOVE (%s)' % r.strip(), r == 'OK\n')
    r = c('PRE_POWER', 'sleep')
    check('PRE_POWER sleep (%s)' % r.strip(), r == 'OK\n')
    check('still running', d.alive())
finally:
    d.stop()

# Settings come back after a restart.
d2 = make()
try:
    os.makedirs(d2.path('/userdata/users/%s/appdata/moonlight' % U), exist_ok=True)
    open(d2.path('/userdata/users/%s/appdata/moonlight/settings.conf' % U), 'w').write('FPS=30\nCODEC=hevc\nBITRATE=12000\n')
    d2.start()
    st = d2.cmd('STATUS')
    check('settings reloaded at start', kv(st, 'fps') == '30' and kv(st, 'codec') == 'hevc' and kv(st, 'bitrate') == '12000')
finally:
    d2.stop()
sys.exit(1 if FAILS else 0)
