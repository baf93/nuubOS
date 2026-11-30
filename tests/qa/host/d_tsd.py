#!/usr/bin/env python3
"""D-TSD: nuubos-tsd (Tailscale) in the host sandbox with a fake downloader:
check, install (download job, installed + version), cancel of a running
install, enable/disable (persisted), login/logout need the running daemon,
remove. The real download and tailnet are the console's (TS-1, stable)."""
# covers: daemon:tsd:STATUS daemon:tsd:SUBSCRIBE daemon:tsd:CHECK daemon:tsd:INSTALL daemon:tsd:CANCEL daemon:tsd:ENABLE daemon:tsd:DISABLE daemon:tsd:REMOVE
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

GET = '''case "$1" in
check) echo "latest=1.99.0"; exit 0 ;;
install) [ -e /run/qa-slow ] && sleep 30; mkdir -p "$2/app" && printf '#!/bin/sh\\nsleep 600\\n' > "$2/app/tailscaled" && chmod +x "$2/app/tailscaled" && echo 1.99.0 > "$2/app/VERSION"; exit 0 ;;
remove) rm -rf "$2/app"; exit 0 ;;
esac
exit 1'''

def wait(d, key, val, secs=5):
    for _ in range(int(secs * 10)):
        if kv(d.cmd('STATUS'), key) == val:
            return True
        time.sleep(0.1)
    return False

d = sandbox.Daemon('tsd', fakes={'/usr/lib/nuubos/nuubos-tailscale-get': GET})
try:
    d.start()
    st = d.cmd('STATUS')
    check('STATUS: not installed, off', kv(st, 'installed') == '0' and kv(st, 'enabled') == '0')
    check('ENABLE before install refused', d.cmd('ENABLE').startswith('ERR not-installed'))
    check('REMOVE before install refused', d.cmd('REMOVE').startswith('ERR not-installed'))
    check('CANCEL without a download refused', d.cmd('CANCEL').startswith('ERR'))
    check('CHECK', d.cmd('CHECK') == 'OK\n' and wait(d, 'job', ''))
    # A slow install, cancelled.
    open(d.path('/run/qa-slow'), 'w').close()
    check('INSTALL (slow) starts a job', d.cmd('INSTALL') == 'OK\n' and wait(d, 'job', 'install', 2))
    check('CANCEL stops it', d.cmd('CANCEL') == 'OK\n' and wait(d, 'job', '') and kv(d.cmd('STATUS'), 'installed') == '0')
    os.unlink(d.path('/run/qa-slow'))
    check('INSTALL', d.cmd('INSTALL') == 'OK\n' and wait(d, 'installed', '1'))
    check('version shown', kv(d.cmd('STATUS'), 'version') == '1.99.0')
    check('downloader called with the app folder', any('install /userdata/tailscale' in l for l in d.fake_calls()))
    check('ENABLE', d.cmd('ENABLE') == 'OK\n' and wait(d, 'enabled', '1'))
    check('tailscaled started', wait(d, 'running', '1', 5))
    r = d.cmd('LOGIN', timeout=8)
    check('LOGIN answers (no tailnet API in the sandbox: %s)' % r.strip(), r.startswith(('OK', 'ERR')))
    r = d.cmd('LOGOUT', timeout=8)
    check('LOGOUT answers (%s)' % r.strip(), r.startswith(('OK', 'ERR')))
    check('setting persisted', 'ENABLED=1' in open(d.path('/state/config/tailscale.conf')).read())
    d.restart()
    check('after restart: still enabled and installed', wait(d, 'enabled', '1') and kv(d.cmd('STATUS'), 'installed') == '1')
    check('DISABLE', d.cmd('DISABLE') == 'OK\n' and wait(d, 'enabled', '0') and wait(d, 'running', '0', 5))
    check('REMOVE', d.cmd('REMOVE') == 'OK\n' and wait(d, 'installed', '0'))
    check('SUBSCRIBE first snapshot', 'installed=' in d.cmd('SUBSCRIBE', timeout=1))
    check('still running', d.alive())
finally:
    d.stop()
sys.exit(1 if FAILS else 0)
