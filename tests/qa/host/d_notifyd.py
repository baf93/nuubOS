#!/usr/bin/env python3
"""D-NOTIFYD: nuubos-notifyd in the host sandbox: a subscriber (the UI)
receives POST, UPDATE and DISMISS from producers; malformed lines are
refused and not relayed; a late subscriber gets the shown notifications
replayed (as POST) while live (progress) notifications are shown."""
# covers: daemon:notifyd:*
import os, socket, sys, time
sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'lib'))
import sandbox  # noqa: E402

FAILS = 0
def check(what, cond):
    global FAILS
    print(('ok   ' if cond else 'FAIL ') + what)
    FAILS += 0 if cond else 1

def subscriber(d):
    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    s.connect(d.sock_path())
    s.sendall(b'SUBSCRIBE\n')
    s.settimeout(0.5)
    return s

def read_all(s, wait=0.6):
    out, end = b'', time.time() + wait
    while time.time() < end:
        try:
            b = s.recv(65536)
            if not b:
                break
            out += b
        except socket.timeout:
            pass
    return out.decode(errors='replace')

d = sandbox.Daemon('notifyd')
try:
    d.start()
    ui = subscriber(d)
    check('SUBSCRIBE answers with the protocol', 'protocol=1' in read_all(ui))
    check('POST accepted', d.cmd('POST id=qa1 event=battery.low percent=12').startswith('OK'))
    got = read_all(ui)
    check('subscriber receives the POST', 'id=qa1' in got and 'event=battery.low' in got and 'percent=12' in got)
    check('UPDATE accepted', d.cmd('UPDATE id=qa1 event=battery.low percent=9').startswith('OK'))
    check('subscriber receives the UPDATE', 'percent=9' in read_all(ui))
    check('live notification (progress) accepted', d.cmd('POST id=qa2 event=wifi.connected ssid=QA progress=40').startswith('OK'))
    read_all(ui)
    late = subscriber(d)
    replay = read_all(late)
    check('late subscriber gets the live notification replayed (one-shot ones are not kept)', 'id=qa2' in replay and 'id=qa1' not in replay)
    check('DISMISS accepted', d.cmd('DISMISS id=qa1').startswith('OK'))
    got = read_all(ui)
    check('subscriber receives the DISMISS', 'DISMISS' in got and 'id=qa1' in got)
    check('DISMISS of the live one', d.cmd('DISMISS id=qa2').startswith('OK'))
    for bad in ('POST event=battery.low', 'POST id=qa3', 'UPDATE', 'DISMISS', 'POST id=a b=c\tevent=x', 'HELLO id=qa1 event=x'):
        r = d.cmd(bad)
        check('refused: %r (%s)' % (bad, r.strip()[:30]), r.startswith('ERR'))
    check('refused lines not relayed', 'qa3' not in read_all(ui))
    third = subscriber(d)
    check('dismissed live notification no longer replayed', 'id=qa2' not in read_all(third))
    check('still running', d.alive())
    for s in (ui, late, third):
        s.close()
finally:
    d.stop()
sys.exit(1 if FAILS else 0)
