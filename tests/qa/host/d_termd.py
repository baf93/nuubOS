#!/usr/bin/env python3
"""D-TERMD: nuubos-termd (Terminal app) in the host sandbox: STATUS/SUBSCRIBE,
OPEN starts the session (foot is not in the sandbox: it exits at once and
termd goes back to idle), KEYBOARD without a session refused, bad values
refused, QUIT and PRE_POWER answer. A live session with the on-screen
keyboard is the console's (TERM-1)."""
# covers: daemon:termd:STATUS daemon:termd:SUBSCRIBE daemon:termd:OPEN daemon:termd:QUIT daemon:termd:PRE_POWER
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

d = sandbox.Daemon('termd')
try:
    d.start()
    st = d.cmd('STATUS')
    check('STATUS idle, keyboard hidden', kv(st, 'state') == 'idle' and kv(st, 'keyboard') == '0')
    check('KEYBOARD without a session refused', d.cmd('KEYBOARD\t1').startswith('ERR no-session'))
    check('OPEN', d.cmd('OPEN') == 'OK\n')
    time.sleep(0.5)
    check('session tried (foot started) and back to idle when it exits', 'foot started' in open(d.tmp + '/daemon.log').read() and kv(d.cmd('STATUS'), 'state') == 'idle')
    check('KEYBOARD bad value refused', d.cmd('KEYBOARD\tqa').startswith('ERR'))
    check('QUIT', d.cmd('QUIT') == 'OK\n')
    check('PRE_POWER sleep', d.cmd('PRE_POWER\tsleep') == 'OK\n')
    check('SUBSCRIBE first snapshot', 'state=' in d.cmd('SUBSCRIBE', timeout=1))
    check('unknown command answered', d.cmd('QA_NOPE').startswith('ERR'))
    check('still running', d.alive())
finally:
    d.stop()
sys.exit(1 if FAILS else 0)
