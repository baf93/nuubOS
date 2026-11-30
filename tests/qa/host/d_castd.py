#!/usr/bin/env python3
"""D-CASTD: nuubos-castd (screen casting) in the host sandbox with a fake
nuubos-cast-session (discovery lines, a session that reaches "casting" and
stops on STOP) and a fake OpenH264 downloader: discovery list, start/stop,
Miracast refused without the encoder, encoder install/cancel/remove, per-user
settings validated. Real Cast/Miracast/DLNA protocols: host test cast.py and
the console (stable)."""
# covers: daemon:castd:*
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
    return v

SESSION = r'''case "$1" in
discover) printf '@rx cast\t127.0.0.1\t8009\tQA TV\tQA Model\t-\n@rx mice\t127.0.0.2\t7250\tQA PC\tPC\t-\n'; sleep 1; exit 0 ;;
cast|dlna|mice) echo "$*" >> /run/qa-cast.log; echo "@info delay=low"; echo "@state casting"; read l; echo "got $l" >> /run/qa-cast.log; exit 0 ;;
esac
exit 1'''
H264 = '''case "$1" in
install) [ -e /run/qa-slow ] && sleep 30; mkdir -p /userdata/cast/openh264 && : > /userdata/cast/openh264/libopenh264.so ;;
remove) rm -rf /userdata/cast/openh264 ;;
esac
exit 0'''
U = '0f0e0d0c-0b0a-4908-8706-050403020100'
d = sandbox.Daemon('castd', fakes={'/usr/lib/nuubos/nuubos-cast-session': SESSION, '/usr/lib/nuubos/nuubos-openh264-get': H264})
for p in ('/run/nuubos/user', '/userdata/users/' + U, '/state/users/' + U):
    os.makedirs(d.path(p), exist_ok=True)

def wait(key, val, secs=5):
    for _ in range(secs * 10):
        if val in kv(d.cmd('STATUS'), key):
            return True
        time.sleep(0.1)
    return False

try:
    d.start()
    c = lambda *a, **k: d.cmd('\t'.join(a), **k)
    check('no user: START refused', c('START', 'x').startswith('ERR no-user'))
    open(d.path('/run/nuubos/user/active'), 'w').write(U + '\n')
    d.restart()
    c = lambda *a, **k: d.cmd('\t'.join(a), **k)
    st = c('STATUS')
    check('STATUS idle, encoder absent', kv(st, 'state') == ['idle'] and kv(st, 'h264') == ['absent'])
    check('DISCOVER', c('DISCOVER') == 'OK\n')
    check('two receivers listed', wait('discovering', '0') and len(kv(c('STATUS'), 'rx')) == 2)
    rx = {r.split('\t')[2]: r.split('\t') for r in kv(c('STATUS'), 'rx')}  # id, name, protocol, delay, model, ready
    check('Miracast receiver not ready without the encoder', rx['mice'][5] == '0' and rx['cast'][5] == '1')
    check('START Miracast without the encoder refused', c('START', rx['mice'][0]).startswith('ERR no-encoder'))
    check('START unknown receiver refused', c('START', 'ffffffffffffffff').startswith('ERR'))
    check('START Google Cast', c('START', rx['cast'][0]) == 'OK\n' and wait('state', 'casting'))
    st = c('STATUS')
    check('receiver name and low delay shown', kv(st, 'receiver_name') == ['QA TV'] and kv(st, 'delay') == ['low'])
    check('session got the receiver address and port', '127.0.0.1 8009' in open(d.path('/run/qa-cast.log')).read())
    check('STOP', c('STOP') == 'OK\n' and wait('state', 'idle'))
    check('session asked to stop', 'got STOP' in open(d.path('/run/qa-cast.log')).read())
    for k, v in (('audio', '0'), ('latency', 'smooth')):
        check('SET %s %s' % (k, v), c('SET', k, v) == 'OK\n' and kv(c('STATUS'), k) == [v])
    check('SET bad values refused', c('SET', 'latency', '300').startswith('ERR') and c('SET', 'qa', '1').startswith('ERR'))
    open(d.path('/run/qa-slow'), 'w').close()
    check('H264_INSTALL (slow) starts', c('H264_INSTALL') == 'OK\n' and wait('h264_job', 'installing', 2))
    check('H264_CANCEL', c('H264_CANCEL') == 'OK\n' and wait('h264_job', '') and kv(c('STATUS'), 'h264') == ['absent'])
    os.unlink(d.path('/run/qa-slow'))
    check('H264_INSTALL', c('H264_INSTALL') == 'OK\n' and wait('h264', 'installed'))
    check('Miracast receiver ready now', any(r.endswith('\t1') and '\tmice\t' in r for r in kv(c('STATUS'), 'rx')))
    check('H264_REMOVE', c('H264_REMOVE') == 'OK\n' and wait('h264', 'absent'))
    d.restart()
    st = d.cmd('STATUS')
    check('after restart: per-user settings kept', kv(st, 'audio') == ['0'] and kv(st, 'latency') == ['smooth'])
    check('PRE_POWER sleep', d.cmd('PRE_POWER\tsleep') == 'OK\n')
    check('SUBSCRIBE first snapshot', 'state=' in d.cmd('SUBSCRIBE', timeout=1))
    check('still running', d.alive())
finally:
    d.stop()
sys.exit(1 if FAILS else 0)
