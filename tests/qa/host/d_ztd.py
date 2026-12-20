#!/usr/bin/env python3
"""D-ZTD: nuubos-ztd (ZeroTier, GitHub #63) in the host sandbox with a fake
zerotier-one (a local API on 127.0.0.1 with the auth token, like the real
one): enable/disable (persisted), node ID, JOIN with the nuubOS policy (no
DNS, no default/global routes), a network's configuration and address
arriving later, a network that does not exist, LEAVE, networks back after
a restart, a crashed zerotier-one (failed=1 until ENABLE). The real
ZeroTier network is the console's (ZT-1)."""
# covers: daemon:ztd:STATUS daemon:ztd:SUBSCRIBE daemon:ztd:ENABLE daemon:ztd:DISABLE daemon:ztd:JOIN daemon:ztd:LEAVE
import json, os, signal, sys, time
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

def networks(text):
    return [l.split('=', 1)[1].split('\t') for l in text.splitlines() if l.startswith('network=')]

# The fake zerotier-one: argv -U HOME. Token + port files like the real one;
# a joined network asks for its configuration for 1 s, then gets an address
# and its networks.d/<id>.conf (what wakes ztd). "dead..." ids do not exist.
FAKE = r'''
import json, os, signal, sys, threading, time
from http.server import BaseHTTPRequestHandler, HTTPServer
home = sys.argv[-1]
nets_dir = os.path.join(home, 'networks.d')
os.makedirs(nets_dir, exist_ok=True)
token = 'qa-token-123'
open(os.path.join(home, 'authtoken.secret'), 'w').write(token)
nets = {}
START = time.time()
SLOW = os.path.exists('/run/qa-slow-api')
for f in os.listdir(nets_dir):
    if f.endswith('.conf') and not f.endswith('.local.conf'):
        nets[f[:-5]] = {'status': 'OK', 'addr': ['10.147.17.5/24', 'fd80::1/88']}
def ready(nid):
    time.sleep(1)
    if nid in nets:
        nets[nid] = {'status': 'OK', 'addr': ['fd80::1/88', '10.147.17.5/24']}
        open(os.path.join(nets_dir, nid + '.conf'), 'w').write('cfg')
class H(BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def reply(self, code, obj):
        b = json.dumps(obj).encode()
        self.send_response(code); self.send_header('Content-Type', 'application/json')
        self.send_header('Content-Length', str(len(b))); self.end_headers(); self.wfile.write(b)
    def authed(self):
        if self.headers.get('X-ZT1-Auth') != token:
            self.reply(401, {}); return False
        return True
    def net(self, nid):
        n = nets[nid]
        return {'id': nid, 'name': 'qa-net' if n['status'] == 'OK' else '', 'status': n['status'],
                'assignedAddresses': n['addr'] if n['status'] == 'OK' else [], 'portDeviceName': 'ztqa0001'}
    def do_GET(self):
        if not self.authed(): return
        if SLOW and time.time() - START < 3: self.reply(503, {}); return
        if self.path == '/status': self.reply(200, {'address': 'a1b2c3d4e5', 'online': True, 'version': '1.16.2'})
        elif self.path == '/network': self.reply(200, [self.net(k) for k in sorted(nets)])
        else: self.reply(404, {})
    def do_POST(self):
        if not self.authed(): return
        body = self.rfile.read(int(self.headers.get('Content-Length', 0)))
        nid = self.path.rsplit('/', 1)[-1]
        open('/run/qa-join.json', 'w').write(body.decode())
        nets[nid] = {'status': 'NOT_FOUND' if nid.startswith('dead') else 'REQUESTING_CONFIGURATION', 'addr': []}
        if not nid.startswith('dead'): threading.Thread(target=ready, args=(nid,), daemon=True).start()
        self.reply(200, self.net(nid))
    def do_DELETE(self):
        if not self.authed(): return
        nid = self.path.rsplit('/', 1)[-1]
        nets.pop(nid, None)
        for f in (nid + '.conf', nid + '.local.conf'):
            try: os.unlink(os.path.join(nets_dir, f))
            except OSError: pass
        self.reply(200, {})
def crash():
    while not os.path.exists('/run/qa-crash'): time.sleep(0.2)
    os._exit(1)
threading.Thread(target=crash, daemon=True).start()
srv = HTTPServer(('127.0.0.1', 0), H)
signal.signal(signal.SIGTERM, lambda *a: os._exit(0))
open(os.path.join(home, 'zerotier-one.port'), 'w').write(str(srv.server_address[1]))
srv.serve_forever()
'''

def wait(d, pred, secs=6):
    for _ in range(int(secs * 10)):
        st = d.cmd('STATUS')
        if pred(st):
            return st
        time.sleep(0.1)
    return None

NET = '8056c2e21c000001'
d = sandbox.Daemon('ztd', fakes={'/usr/sbin/zerotier-one': 'exec python3 -I /run/fake-zt.py "$@"'})
try:
    d.start()
    open(d.path('/run/fake-zt.py'), 'w').write(FAKE)
    st = d.cmd('STATUS')
    check('STATUS: off, not running', kv(st, 'enabled') == '0' and kv(st, 'running') == '0')
    check('JOIN while off refused', d.cmd('JOIN ' + NET).startswith('ERR not-running'))
    check('ENABLE', d.cmd('ENABLE') == 'OK\n')
    st = wait(d, lambda s: kv(s, 'ready') == '1')
    check('zerotier-one up, node ID read through the authenticated API', st is not None and kv(st, 'node') == 'a1b2c3d4e5'
          and kv(st, 'online') == '1' and kv(st, 'version') == '1.16.2')
    check('started with -U and its home', any('-U /state/zerotier' in l for l in d.fake_calls()))
    check('bad network ID refused', d.cmd('JOIN 12345').startswith('ERR network-id') and
          d.cmd('JOIN zzzzzzzzzzzzzzzz').startswith('ERR network-id'))
    check('JOIN', d.cmd('JOIN ' + NET) == 'OK\n')
    pol = json.load(open(d.path('/run/qa-join.json')))
    check('policy: managed addresses only (no DNS, default or global routes)',
          pol == {'allowManaged': True, 'allowGlobal': False, 'allowDefault': False, 'allowDNS': False})
    st = wait(d, lambda s: any(n[0] == NET and n[2] == 'REQUESTING_CONFIGURATION' for n in networks(s)), 2)
    check('network listed while it asks for its configuration', st is not None)
    st = wait(d, lambda s: any(n[0] == NET and n[2] == 'OK' for n in networks(s)), 6)
    n = [x for x in networks(st or '') if x[0] == NET]
    check('configuration arrives: OK, name, IPv4 first without prefix, device (%s)' % n,
          n and n[0][1:] == ['qa-net', 'OK', '10.147.17.5,fd80::1', 'ztqa0001'])
    check('unknown network shows NOT_FOUND', d.cmd('JOIN deadbeef00000000') == 'OK\n' and
          wait(d, lambda s: any(x[2] == 'NOT_FOUND' for x in networks(s)), 4) is not None)
    check('LEAVE the unknown one', d.cmd('LEAVE deadbeef00000000') == 'OK\n' and
          wait(d, lambda s: len(networks(s)) == 1, 4) is not None)
    check('setting persisted', 'ENABLED=1' in open(d.path('/state/config/zerotier.conf')).read())
    d.restart()
    st = wait(d, lambda s: kv(s, 'ready') == '1' and any(x[0] == NET and x[2] == 'OK' for x in networks(s)), 8)
    check('after restart: on again, the network back', st is not None)
    sub = d.cmd('SUBSCRIBE', timeout=1)
    check('SUBSCRIBE first snapshot', 'node=a1b2c3d4e5' in sub and sub.endswith('end=1\n'))
    check('LEAVE', d.cmd('LEAVE ' + NET) == 'OK\n' and wait(d, lambda s: not networks(s), 4) is not None)
    # zerotier-one dies on its own: failed until ENABLE.
    open(d.path('/run/qa-crash'), 'w').close()
    check('crashed zerotier-one: failed=1, not restarted',
          wait(d, lambda s: kv(s, 'failed') == '1' and kv(s, 'running') == '0', 4) is not None)
    os.unlink(d.path('/run/qa-crash'))
    check('ENABLE starts it again', d.cmd('ENABLE') == 'OK\n' and wait(d, lambda s: kv(s, 'ready') == '1', 6) is not None)
    # The API answers late (503 for 3 s) while clients ask every 100 ms: the
    # settle deadline still re-reads it (a poll() timeout alone was restarted
    # by every client, ZT-1 2026-12-20).
    check('DISABLE before the slow start', d.cmd('DISABLE') == 'OK\n' and wait(d, lambda s: kv(s, 'running') == '0', 4) is not None)
    open(d.path('/run/qa-slow-api'), 'w').close()
    t0 = time.time()
    check('slow API: ENABLE', d.cmd('ENABLE') == 'OK\n')
    st = wait(d, lambda s: kv(s, 'ready') == '1', 10)
    check('slow API: ready within 3 s + one settle step (%.1f s)' % (time.time() - t0), st is not None and time.time() - t0 < 7)
    os.unlink(d.path('/run/qa-slow-api'))
    check('DISABLE', d.cmd('DISABLE') == 'OK\n' and wait(d, lambda s: kv(s, 'running') == '0' and kv(s, 'enabled') == '0', 4) is not None)
    check('LEAVE while off refused', d.cmd('LEAVE ' + NET).startswith('ERR not-running'))
    check('still running', d.alive())
finally:
    d.stop()
sys.exit(1 if FAILS else 0)
