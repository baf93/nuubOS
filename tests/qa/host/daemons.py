#!/usr/bin/env python3
"""DAEMONS-1: every C daemon, unmodified, in the host sandbox (lib/sandbox.py):
it builds, starts, opens its socket, and survives EVERY command of the
inventory sent bare and with junk arguments (it answers or closes, within the
timeout, and is still running afterwards). Catches crashes, hangs and
missing argument checks; functional behaviour is in the per-daemon tests.

  daemons.py [--list] [daemon ...]
Prints "ok|FAIL|SKIP <daemon> ..." and "robust daemon:<d>:<CMD>" lines.
"""
import os, re, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(os.path.dirname(HERE), 'lib'))
sys.path.insert(0, os.path.join(os.path.dirname(HERE), 'coverage'))
import sandbox, inventory  # noqa: E402

# Daemons whose socket has another name, or that need the console's hardware
# or session to start at all (then they are tested on the device only).
SOCK = {'systemd': 'systemd', 'localizationd': 'localizationd'}
DEVICE_ONLY = {
    'lightingd': 'no socket of its own (a D-Bus service following the other daemons): console only',
    'rgbd': 'exits without RGB hardware: console only',
    'wifid': 'needs a real wlan0 and wpa_supplicant: console only',
}
JUNK = ['', '\tqa', '\tqa\tqa\tqa', ' ' + 'x' * 300, '\t../../etc/passwd', '\t-1']


def main():
    items = inventory.items()
    daemons = {}
    for i in items:
        if i.startswith('daemon:'):
            _, d, c = i.split(':')
            daemons.setdefault(d, []).append(c)
    want = [a for a in sys.argv[1:] if not a.startswith('-')]
    if '--list' in sys.argv:
        print('\n'.join(sorted(daemons)))
        return 0
    fails = 0
    for d in sorted(daemons):
        if want and d not in want:
            continue
        if d in DEVICE_ONLY:
            print('SKIP %s: %s' % (d, DEVICE_ONLY[d]))
            continue
        dm = sandbox.Daemon(d, SOCK.get(d))
        try:
            try:
                dm.start()
            except RuntimeError as e:
                fails += 1
                print('FAIL %s: does not start in the sandbox (%s)' % (d, str(e)[:200]))
                continue
            t0 = time.time()
            bad = []
            # Nobody but root: its clients are all root (audit 2026-12-28).
            mode = os.stat(dm.sock_path()).st_mode & 0o777
            if mode & 0o007:
                bad.append('socket open to every user (%o)' % mode)
            for c in sorted(daemons[d]):
                for j in JUNK:
                    if not dm.alive():
                        break
                    try:
                        out = dm.cmd(c + j, timeout=4)
                    except OSError as e:
                        out = '<%s>' % e
                    if '<timeout>' in out or not dm.alive():
                        bad.append('%s%s -> %s' % (c, j[:12].replace('\t', '\\t'), 'hang' if dm.alive() else 'CRASH ' + dm.logtail(2)))
                        break
                if not dm.alive():
                    break
                if not bad or not bad[-1].startswith(c):
                    print('robust daemon:%s:%s' % (d, c))
            if bad:
                fails += 1
                print('FAIL %s: %s' % (d, '; '.join(bad[:4])))
            else:
                print('ok   %s: %d commands x %d argument sets (%.1fs)' % (d, len(daemons[d]), len(JUNK), time.time() - t0))
        finally:
            dm.stop()
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main())
