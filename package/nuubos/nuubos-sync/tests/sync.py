#!/usr/bin/env python3
# Host test: nuubos-syncd runs Syncthing only for the active, enabled user
# (switches with the user, no restart storm), applies the nuubOS policy
# (device name, local-only network, no reports, the user's folders shared
# with every accepted device), publishes snapshots to subscribers when
# Syncthing's events say something changed, and raises/dismisses the
# "sync.request" notification, and waits for the saves to be in sync after
# a sleep (WAIT_WAKE). nuubos-syncctl is its command line. Fake
# Syncthing (REST on the unix socket) and fake notifyd.
# Run: python3 package/nuubos/nuubos-sync/tests/sync.py
import json, os, socket, subprocess, sys, tarfile, tempfile, threading, time

here = os.path.dirname(os.path.abspath(__file__))
root = os.path.abspath(os.path.join(here, '..', '..', '..', '..'))
src = os.path.join(here, '..', 'src')
t = tempfile.mkdtemp()
run, users, state_users = t + '/run', t + '/users', t + '/state'
U1, U2 = 'aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa', 'bbbbbbbb-bbbb-bbbb-bbbb-bbbbbbbbbbbb'
for d in (run + '/user', users + '/' + U1, users + '/' + U2, state_users + '/' + U1, t + '/inc/cjson', t + '/inc/nuubos'):
    os.makedirs(d, exist_ok=True)
open(state_users + '/' + U1 + '/profile.conf', 'w').write('USER_ID=%s\nUSER_NAME=Mario\n' % U1)
open(t + '/model', 'w').write('Anbernic RG40XX-V\n')
with tarfile.open(root + '/dl/cjson/cjson-1.7.19.tar.gz') as tf:
    for m in tf.getmembers():
        if m.name.endswith(('/cJSON.c', '/cJSON.h')):
            m.name = os.path.basename(m.name); tf.extract(m, t + '/inc/')
open(t + '/inc/cjson/cJSON.h', 'w').write(open(t + '/inc/cJSON.h').read())
open(t + '/inc/nuubos/notify.h', 'w').write(open(root + '/package/nuubos/nuubos-notify/src/notify.h').read())

MY = 'SELF111-AAAAAAA-BBBBBBB-CCCCCCC-DDDDDDD-EEEEEEE-FFFFFFF-GGGGGGG'
PEER = 'PEER222-AAAAAAA-BBBBBBB-CCCCCCC-DDDDDDD-EEEEEEE-FFFFFFF-GGGGGGG'
NEAR = 'NEAR333-AAAAAAA-BBBBBBB-CCCCCCC-DDDDDDD-EEEEEEE-FFFFFFF-GGGGGGG'
OLD = 'OLD4444-AAAAAAA-BBBBBBB-CCCCCCC-DDDDDDD-EEEEEEE-FFFFFFF-GGGGGGG'

fake = t + '/syncthing'
open(fake, 'w').write(r'''#!/usr/bin/env python3
import http.server, json, os, socketserver, sys, threading, time, urllib.parse
args = dict(a.split("=", 1) for a in sys.argv[2:] if "=" in a)
home = args["--home"]; key = os.environ["STGUIAPIKEY"]; assert "--gui-apikey" not in args; sock = args["--gui-address"][len("unix://"):]
open(home + "/ran", "a").write("x")
open(home + "/env", "w").write(os.environ.get("STMONITORED", ""))
if os.path.exists(home + "/crash"): sys.exit(3)
if os.path.exists(home + "/deaf"): import signal; signal.signal(signal.SIGTERM, signal.SIG_IGN)
MY, PEER, NEAR, OLD = %r, %r, %r, %r
st = {"options": {}, "folders": {"nuubos-saves": {"id": "nuubos-saves"}}, "devices": {MY: {"deviceID": MY, "name": "nuubos"}},
      "pending": {PEER: {"name": "Laptop", "address": "192.168.1.20:22000", "time": time.strftime("%%Y-%%m-%%dT%%H:%%M:%%SZ", time.gmtime())},
                  OLD: {"name": "nuubos", "address": "127.0.0.1:22000", "time": "2026-01-01T10:00:00.123+02:00"}},
      "ignored": [],
      "offers": {"retro-saves": {"offeredBy": {PEER: {"label": "RetroArch Saves", "time": "2026-10-21T08:00:00Z", "receiveEncrypted": False}}},
                 "zz-music": {"offeredBy": {PEER: {"label": "Music", "time": "2026-10-21T08:00:00Z"}}},
                 "enc-x": {"offeredBy": {PEER: {"label": "Secret", "time": "2026-10-21T08:00:00Z", "receiveEncrypted": True}}}}}
events, cond = [], threading.Condition()
def emit(kind, data):
    with cond:
        events.append({"id": len(events) + 1, "type": kind, "data": data}); cond.notify_all()
def save():  # whole or not at all: the test reads it meanwhile; requests come on several threads
    n = "%%s/state.json.%%d" %% (home, threading.get_ident())
    with open(n, "w") as f: json.dump(st, f)
    os.replace(n, home + "/state.json")
save()
class H(http.server.BaseHTTPRequestHandler):
    def address_string(self): return "unix"
    def log_message(self, *a): pass
    def out(self, code, obj=None):
        b = json.dumps(obj).encode() if obj is not None else b""
        self.send_response(code); self.send_header("Content-Length", str(len(b))); self.end_headers(); self.wfile.write(b)
    def auth(self):
        if self.headers.get("X-API-Key") != key: self.out(403); return False
        return True
    def body(self): return json.loads(self.rfile.read(int(self.headers.get("Content-Length", 0))) or b"null")
    def do_GET(self):
        if not self.auth(): return
        u = urllib.parse.urlparse(self.path); q = urllib.parse.parse_qs(u.query); p = u.path
        if p == "/rest/system/status": self.out(200, {"myID": MY})
        elif p == "/rest/config/devices": self.out(200, list(st["devices"].values()))
        elif p.startswith("/rest/config/devices/"):
            dv = st["devices"].get(urllib.parse.unquote(p.rpartition("/")[2]))
            self.out(200, dv) if dv else self.out(404)
        elif p == "/rest/cluster/pending/folders": self.out(200, st["offers"])
        elif p == "/rest/config/folders": self.out(200, list(st["folders"].values()))
        elif p == "/rest/config": self.out(200, {"remoteIgnoredDevices": st["ignored"], "devices": list(st["devices"].values())})
        elif p == "/rest/system/connections":
            self.out(200, {"connections": {d: {"connected": d == PEER and not os.path.exists(home + "/gone"), "address": "192.168.1.20:22000"} for d in st["devices"]}})
        elif p == "/rest/cluster/pending/devices": self.out(200, st["pending"])
        elif p == "/rest/system/discovery":
            self.out(200, {NEAR: {"addresses": ["tcp://[fe80::1]:22000", "tcp://192.168.1.30:22000"]}, MY: {"addresses": []}})
        elif p in ("/rest/db/need", "/rest/db/remoteneed", "/rest/db/completion", "/rest/db/file", "/rest/stats/device"):
            g = json.load(open(home + "/game.json")); fo = q.get("folder", [""])[0].rpartition("-")[2]
            if p.endswith("/need"): self.out(200, {"progress": [], "queued": [], "rest": g.get("need", {}).get(fo, [])})
            elif p.endswith("remoteneed"): self.out(200, {"files": [{"name": n} for n in g.get("lacks", {}).get(fo, [])]})
            elif p.endswith("completion"):
                self.out(200, {"completion": 1, "needItems": len(g.get("lacks", {}).get(fo, [])), "needDeletes": 0, "remoteState": g.get("remote", "valid")})
            elif p.endswith("device"): self.out(200, {PEER: {"lastSeen": g.get("seen", "1970-01-01T00:00:00Z")}})
            else:
                m = g.get("files", {}).get(fo + "/" + q["file"][0])
                self.out(200, {"local": {"modified": m}}) if m else self.out(404)
        elif p == "/rest/db/status":
            need = int(open(home + "/need").read()) if os.path.exists(home + "/need") else 0
            self.out(200, {"state": "idle", "needTotalItems": need})
        elif p == "/rest/events":
            since = int(q.get("since", ["0"])[0])
            with cond:
                cond.wait_for(lambda: len(events) > since, timeout=1.0)
                self.out(200, events[since:])
        else: self.out(404)
    def do_POST(self):
        if not self.auth(): return
        u = urllib.parse.urlparse(self.path); q = urllib.parse.parse_qs(u.query); p = u.path
        dev = q.get("device", [""])[0]
        if p == "/rest/config/folders":
            b = self.body(); st["folders"][b["id"]] = b; st["offers"].pop(b["id"], None)
            save(); emit("ConfigSaved", {}); return self.out(200)
        if p not in ("/rest/system/pause", "/rest/system/resume") or dev not in st["devices"]: return self.out(404)
        # Pause closes the device's connections, resume dials it at once.
        open(home + "/kicks", "a").write(p.rpartition("/")[2] + " " + dev + "\n")
        st["devices"][dev]["paused"] = p.endswith("pause"); save()
        if p.endswith("resume") and not os.path.exists(home + "/away"):
            emit("DeviceConnected", {"id": dev})
            emit("ClusterConfigReceived", {"device": dev})
            for f in list(st["folders"]): emit("StateChanged", {"folder": f, "from": "syncing", "to": "idle"})
        self.out(200)
    def do_PUT(self):
        if not self.auth(): return
        p = urllib.parse.urlparse(self.path).path; b = self.body()
        # Syncthing decodes the address first: an id with a "/" is not found.
        kind, _, ident = urllib.parse.unquote(p).rpartition("/")
        if kind == "/rest/config/folders":
            st["folders"][ident] = b
            if st["offers"].pop(ident, None): emit("PendingFoldersChanged", {})
            if ident == "nuubos-covers":
                emit("StateChanged", {"folder": "nuubos-covers", "from": "syncing", "to": "idle"})
        elif kind == "/rest/config/devices":
            st["devices"][ident] = b; st["pending"].pop(ident, None); emit("PendingDevicesChanged", {})
        elif p == "/rest/config/folders": st["folders"] = {x["id"]: x for x in b}
        elif p == "/rest/config": st["ignored"] = b.get("remoteIgnoredDevices", [])
        else: return self.out(404)
        save(); emit("ConfigSaved", {}); self.out(200)
    def do_PATCH(self):
        if not self.auth(): return
        p = urllib.parse.urlparse(self.path).path; b = self.body()
        if p == "/rest/config/options": st["options"].update(b)
        elif p.startswith("/rest/config/devices/") and p.rpartition("/")[2] in st["devices"]:
            st["devices"][p.rpartition("/")[2]].update(b)
        else: return self.out(404)
        save(); emit("ConfigSaved", {}); self.out(200)
    def do_DELETE(self):
        if not self.auth(): return
        u = urllib.parse.urlparse(self.path); q = urllib.parse.parse_qs(u.query); p = u.path
        if p == "/rest/cluster/pending/devices":
            st["pending"].pop(q.get("device", [""])[0], None); save(); emit("PendingDevicesChanged", {}); return self.out(200)
        if p == "/rest/cluster/pending/folders":
            st["offers"].pop(q.get("folder", [""])[0], None); save(); emit("PendingFoldersChanged", {}); return self.out(200)
        kind, _, ident = urllib.parse.unquote(p).rpartition("/")
        if kind not in ("/rest/config/folders", "/rest/config/devices"): return self.out(404)
        tbl = st["folders" if kind.endswith("folders") else "devices"]
        code = 200 if tbl.pop(ident, None) is not None else 404
        save(); emit("ConfigSaved", {}); self.out(code)
class S(socketserver.ThreadingMixIn, socketserver.UnixStreamServer): daemon_threads = True
try: os.unlink(sock)
except OSError: pass
# Like Syncthing under load: the socket file is there (bind) a moment
# before it accepts (listen); syncd must ask again.
srv = S(sock, H, bind_and_activate=False)
srv.server_bind(); time.sleep(0.4); srv.server_activate()
def later():
    time.sleep(0.5)
    emit("StateChanged", {"folder": "nuubos-mario-saves", "from": "idle", "to": "syncing"})
    emit("FolderCompletion", {"folder": "nuubos-mario-saves", "device": PEER, "completion": 42.5})
threading.Thread(target=later, daemon=True).start()
srv.serve_forever()
''' % (MY, PEER, NEAR, OLD))
os.chmod(fake, 0o755)

# Fake notifyd: collects the lines.
notes = []
nsock = run + '/notifyd.sock'
ns = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM); ns.bind(nsock); ns.listen(8)
def notifyd():
    while True:
        try: c, _ = ns.accept()
        except OSError: return
        notes.append(c.recv(4096).decode()); c.close()
threading.Thread(target=notifyd, daemon=True).start()

# Fake libraryd: counts SCAN requests.
scans = []
ls = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM); ls.bind(run + '/libraryd.sock'); ls.listen(8)
def libraryd():
    while True:
        try: c, _ = ls.accept()
        except OSError: return
        scans.append(c.recv(64).decode()); c.close()
threading.Thread(target=libraryd, daemon=True).start()

cc = ['gcc', '-std=c11', '-D_GNU_SOURCE', '-Wall', '-Wextra', '-Werror', '-Wno-format-truncation', '-I' + t + '/inc',
      '-DRUN_ROOT="%s"' % run, '-DUSERDATA_USERS="%s"' % users, '-DSTATE_USERS="%s"' % state_users,
      '-DMODEL_FILE="%s"' % (t + '/model'), '-DWIFI_OPERSTATE="%s"' % (t + '/operstate'), '-DWIFI_IPV4_FILE="%s"' % (t + '/ipv4'), '-DNUUBOS_NOTIFY_SOCKET="%s"' % nsock,
      '-DUSERDATA_ROOT="%s"' % (t + '/ud'), '-DSCRAPER_BIN="%s"' % (t + '/scraper'), '-DLIBRARY_SOCKET="%s"' % (run + '/libraryd.sock')]
open(t + '/scraper', 'w').write('#!/bin/sh\necho "$@" >> "%s/scraper.log"\n' % t)
os.chmod(t + '/scraper', 0o755)
subprocess.check_call(cc + ['-DSYNCTHING_BIN="%s"' % fake, src + '/syncd.c', t + '/inc/cJSON.c', '-o', t + '/syncd',
                            '-lcurl', '-lpthread'])
subprocess.check_call(cc + [src + '/syncctl.c', '-o', t + '/syncctl'])
fails = 0
def check(n, c):
    global fails
    if not c: print('[FAIL]', n); fails += 1
def ctl(*a): return subprocess.run([t + '/syncctl'] + list(a), capture_output=True, text=True).stdout
def wait(c, s=8):
    e = time.time() + s
    while time.time() < e:
        if c(): return True
        time.sleep(0.05)
    return False
def set_user(u):
    open(run + '/user/active.tmp', 'w').write(u + '\n'); os.rename(run + '/user/active.tmp', run + '/user/active')
def fstate(): return json.load(open(users + '/' + U1 + '/appdata/syncthing/state.json'))
def conf(): return open(users + '/' + U1 + '/appdata/syncthing/nuubos.conf').read()

# Subscriber: every snapshot it receives.
snaps = []
def subscribe():
    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    s.connect(run + '/syncd.sock'); s.sendall(b'SUBSCRIBE\n')
    buf = ''
    while True:
        b = s.recv(65536)
        if not b: return
        buf += b.decode()
        while 'end=1\n' in buf:
            one, buf = buf.split('end=1\n', 1); snaps.append(one)
def last(): return snaps[-1] if snaps else ''

set_user(U1)
os.makedirs(run + '/storage', exist_ok=True)
d = subprocess.Popen([t + '/syncd'], stderr=open(t + '/syncd.log', 'w'))
try:
    check('socket up', wait(lambda: os.path.exists(run + '/syncd.sock')))
    threading.Thread(target=subscribe, daemon=True).start()
    check('disabled by default', wait(lambda: 'enabled=0' in last() and 'running=0' in last() and 'setup=0' in last()))
    check('folder before enabling (saves by default)', ctl('folder', 'states', 'on').startswith('OK')
          and 'FOLDERS=saves,states' in conf())
    check('enable', ctl('enable').startswith('OK'))
    # Syncthing waits for nuubUI (boot audit 2026-10-22).
    time.sleep(0.5)
    check('not started before ui-ready', 'running=0' in last())
    open(run + '/ui-ready', 'w').close()
    check('runs, becomes ready', wait(lambda: 'ready=1' in last()))
    check('per-user api key', 'APIKEY=' in conf())
    check('no monitor process', open(users + '/' + U1 + '/appdata/syncthing/env').read() == 'yes')
    s = fstate()
    check('device name = profile · model', s['devices'][MY]['name'] == 'Mario · RG40XX-V')
    o = s['options']
    check('local only, no reports', o.get('globalAnnounceEnabled') is False and o.get('relaysEnabled') is False
          and o.get('natEnabled') is False and o.get('crashReportingEnabled') is False and o.get('urAccepted') == -1)
    f = s['folders'].get('nuubos-mario-saves', {})
    check('saves folder per user, exFAT, trash can', f.get('path') == users + '/' + U1 + '/saves'
          and f.get('ignorePerms') is True and f.get('versioning', {}).get('type') == 'trashcan')
    check('per-user folder id and label carry the profile name', f.get('label') == 'nuubOS Saves · Mario')
    check('old shared id removed', 'nuubos-saves' not in s['folders'])
    check('states folder too', 'nuubos-mario-states' in s['folders'] and 'nuubos-mario-screenshots' not in s['folders'])
    snap = last()
    check('snapshot identity', 'device_id=' + MY in snap and 'device_name=Mario · RG40XX-V' in snap)
    check('snapshot pending + nearby (IPv4, not self)', 'pending=%s\tLaptop\t192.168.1.20' % PEER in snap
          and 'nearby=%s\t192.168.1.30' % NEAR in snap and 'nearby=' + MY not in snap)
    check('stale request dropped, no notification', 'pending=' + OLD not in snap
          and not any('sync.OLD4444' in n for n in notes) and 'OLD4444' not in json.dumps(fstate().get('pending', {})))
    check('request notification', wait(lambda: any('event=sync.request' in n and 'name=Laptop' in n for n in notes)))
    check('add (accept) device', ctl('add', PEER, 'Laptop').startswith('OK'))
    s = fstate()
    check('folders shared with it', all(any(x['deviceID'] == PEER for x in s['folders'][k]['devices'])
                                        for k in ('nuubos-mario-saves', 'nuubos-mario-states')))
    check('device listed connected, request gone', wait(lambda: 'device=%s\tLaptop\t1' % PEER in last()
                                                         and 'pending=' not in last()))
    check('request notification dismissed', wait(lambda: any(n.startswith('DISMISS id=sync.PEER222') for n in notes)))
    check('event-driven folder state + completion', wait(lambda: 'folder=saves\t1\tsyncing' in last()
                                                          and '\t1\t42\t192.168.1.20' in last()))
    # GAME: are a game's files in sync (2027-01-01)? Asked by Game Details
    # and Start Game with the paths of emud's SAVE_FILES.
    gdir = users + '/' + U1
    ghome = gdir + '/appdata/syncthing'
    def iso(t_): return time.strftime('%Y-%m-%dT%H:%M:%S.123Z', time.gmtime(t_))
    def game(files=None, gone=False, newer=None, **k):
        if newer: k['need'] = {'saves': [{'name': n, 'modifiedBy': PEER[:7]} for n in newer]}
        if files is not None:
            k['files'] = {n: iso(v) for n, v in files.items()}
        open(ghome + '/game.json', 'w').write(json.dumps(k)); open(ghome + '/need', 'w').write(str(1 if newer else 0))
        if gone: open(ghome + '/gone', 'w').close()
        elif os.path.exists(ghome + '/gone'): os.unlink(ghome + '/gone')
        s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM); s.connect(run + '/syncd.sock')
        s.sendall(('GAME\t%s/saves/gba/Zelda\t%s/states/gba/Zelda\n' % (gdir, gdir)).encode())
        out = s.recv(4096).decode(); s.close(); return out.rstrip('\n').split('\t')
    os.makedirs(gdir + '/saves/gba', exist_ok=True)
    srm, now = gdir + '/saves/gba/Zelda.srm', time.time()
    open(srm, 'w').write('x'); os.utime(srm, (now - 900, now - 900))
    have = {'saves/gba/Zelda.srm': now - 900}
    check('game: up to date', game(have) == ['OK ok', '', '0', ''])
    check('game: another game waiting is not this one', game(have, newer=['gba/Zelda 2.srm'], lacks={'saves': ['gba/Zelda 2.srm']}) == ['OK ok', '', '0', ''])
    check('game: on its way to a connected device', game(have, lacks={'saves': ['gba/Zelda.srm']})[0] == 'OK syncing')
    check('game: the device is away and has no copy', game(have, gone=True, lacks={'states': ['gba/Zelda.state1']})[:2] == ['OK waiting', 'Laptop'])
    r = game(have, gone=True, seen=iso(now - 7200))
    check('game: the device is away and has it all', r[0] == 'OK last' and abs(int(r[2]) - (now - 7200)) < 2
          and r[3] == time.strftime('%H:%M', time.localtime(now - 7200)))
    check('game: a newer save on its way here', game(have, newer=['gba/Zelda.srm'])[0] == 'OK syncing'
          and game(have, newer=['gba/Zelda.srm'], gone=True, seen=iso(now - 7200))[:2] == ['OK waiting', 'Laptop'])
    check('game: not looked at by Syncthing yet', game({'saves/gba/Zelda.srm': now - 5000})[0] == 'OK syncing'
          and game({'saves/gba/Zelda.srm': now - 5000}, gone=True, seen=iso(now - 7200))[:2] == ['OK waiting', 'Laptop'])
    check('game: a file the user keeps out of Syncthing', game({})[0] == 'OK ok')
    check('game: no device shares the folder', game(have, remote='notSharing') == ['OK off', '', '0', ''])
    for n in ('/game.json', '/need'): os.unlink(ghome + n)
    # Wait for Sync After Sleep (user request 2026-12-19).
    home1 = users + '/' + U1 + '/appdata/syncthing'
    def kicks(): return open(home1 + '/kicks').read() if os.path.exists(home1 + '/kicks') else ''
    check('wait-wake off by default', 'wait_wake=0' in last() and 'settling=0' in last())
    check('wake with the setting off: no wait', ctl('wake').startswith('OK') and 'settling=0' in ctl('status') and not kicks())
    check('wait-wake on', ctl('wait-wake', 'on').startswith('OK') and 'WAIT_WAKE=1' in conf()
          and wait(lambda: 'wait_wake=1' in last()))
    open(t + '/operstate', 'w').write('up\n')
    open(t + '/ipv4', 'w').close()
    open(home1 + '/need', 'w').write('2')
    check('wake: settling, devices redialed (pause + resume)', ctl('wake').startswith('OK')
          and wait(lambda: 'settling=1' in last())
          and wait(lambda: kicks() == 'pause %s\nresume %s\n' % (PEER, PEER))
          and fstate()['devices'][PEER].get('paused') is False)
    time.sleep(4)
    check('files still to pull: still settling', 'settling=1' in ctl('status'))
    open(home1 + '/need', 'w').write('0')
    ctl('internet', 'off')  # any Syncthing event: syncd looks again
    check('in sync: settling over (quiet since the last change)', wait(lambda: 'settling=0' in last(), 4))
    # Already in sync: over right after the device is back plus the quiet window.
    open(home1 + '/kicks', 'w').close()
    t0 = time.time()
    ctl('wake')
    check('already in sync: over in about a second', wait(lambda: 'pause' in kicks() and 'settling=0' in last(), 5)
          and 0.9 <= time.time() - t0 < 2.5)
    # A device that does not come back (off, another network): no wait for it.
    open(home1 + '/away', 'w').close()
    open(home1 + '/kicks', 'w').close()
    t0 = time.time()
    check('device away: still settling right after the dial', ctl('wake').startswith('OK')
          and wait(lambda: 'resume' in kicks()) and 'settling=1' in ctl('status'))
    check('device away: over once it counts as away (6 s)', wait(lambda: 'settling=0' in last(), 10)
          and 5.5 <= time.time() - t0 < 9)
    os.unlink(home1 + '/away')
    open(t + '/operstate', 'w').write('down\n')
    open(home1 + '/kicks', 'w').close()
    check('wake with Wi-Fi down: settling, no dial yet', ctl('wake').startswith('OK')
          and wait(lambda: 'settling=1' in last()) and not kicks())
    check('skip-wait ends it', ctl('skip-wait').startswith('OK') and wait(lambda: 'settling=0' in last()))
    open(t + '/operstate', 'w').write('up\n')
    os.unlink(t + '/ipv4')
    t0 = time.time()
    check('Wi-Fi up without an address yet: settling, no dial yet', ctl('wake').startswith('OK')
          and wait(lambda: 'settling=1' in last()) and time.sleep(max(0, 0.8 - (time.time() - t0))) is None
          and not kicks())
    check('no address after 1.5 s: dialed anyway', wait(lambda: 'resume' in kicks(), 4)
          and 1.3 <= time.time() - t0 < 3)
    ctl('skip-wait')
    open(t + '/ipv4', 'w').close()
    open(run + '/wifi-user-disconnected', 'w').close()
    check('Wi-Fi off by the user: no wait', ctl('wake').startswith('OK') and 'settling=0' in ctl('status'))
    os.unlink(run + '/wifi-user-disconnected')
    check('wait-wake off', ctl('wait-wake', 'off').startswith('OK') and 'WAIT_WAKE' not in conf()
          and wait(lambda: 'wait_wake=0' in last()))
    r = ctl('folder', 'library', 'on')
    check('library on: covers + metadata (console store)', r.startswith('OK')
          and fstate()['folders'].get('nuubos-covers', {}).get('path') == t + '/ud/library/covers'
          and fstate()['folders'].get('nuubos-metadata', {}).get('path') == t + '/ud/library/metadata'
          and 'FOLDERS=saves,states,library' in conf())
    sheets = t + '/ud/library/metadata'
    check('shared sheets: marked, packs never sent, one file per game again',
          os.path.isdir(sheets + '/.stfolder') and 'games.pack' in open(sheets + '/.stignore').read()
          and wait(lambda: os.path.exists(t + '/scraper.log') and 'unpack' in open(t + '/scraper.log').read()))
    check('covers pulled -> library rescan', wait(lambda: any(x.startswith('SCAN') for x in scans)))
    check('history on: the user\'s library/consoles', ctl('folder', 'history', 'on').startswith('OK')
          and fstate()['folders'].get('nuubos-mario-history', {}).get('path') == users + '/' + U1 + '/library/consoles'
          and wait(lambda: 'folder=history\t1' in last() and 'folder=library\t1\t' in last()))
    check('library off removes both folders', ctl('folder', 'library', 'off').startswith('OK')
          and 'nuubos-covers' not in fstate()['folders'] and 'nuubos-metadata' not in fstate()['folders'])
    # ROM folders (user request 2026-10-28): the console's, off by default.
    check('roms on: the internal card\'s roms folder', ctl('folder', 'roms', 'on').startswith('OK')
          and fstate()['folders'].get('nuubos-roms', {}).get('path') == t + '/ud/roms'
          and fstate()['folders']['nuubos-roms'].get('paused') is False and 'roms' in conf())
    check('roms-sd2 on without a card: paused at the card path, nothing created',
          ctl('folder', 'roms-sd2', 'on').startswith('OK')
          and fstate()['folders'].get('nuubos-roms-sd2', {}).get('paused') is True
          and fstate()['folders']['nuubos-roms-sd2'].get('path') == '/media/sd2/roms')
    os.makedirs(t + '/sd2', exist_ok=True)
    with open(run + '/storage/.sd2.tmp', 'w') as f:
        f.write('SD2_STATE=ready\nSD2_PATH=%s\n' % (t + '/sd2'))
    os.rename(run + '/storage/.sd2.tmp', run + '/storage/sd2.status')
    check('SD2 ready: the folder resumes on the card',
          wait(lambda: fstate()['folders'].get('nuubos-roms-sd2', {}).get('paused') is False
               and fstate()['folders']['nuubos-roms-sd2'].get('path') == t + '/sd2/roms')
          and os.path.isdir(t + '/sd2/roms'))
    check('roms on an existing share', ctl('folder-id', 'roms', 'my-rom-library').startswith('OK')
          and 'ID_roms=my-rom-library' in conf()
          and fstate()['folders'].get('my-rom-library', {}).get('path') == t + '/ud/roms'
          and 'nuubos-roms' not in fstate()['folders'])
    check('roms off', ctl('folder', 'roms', 'off').startswith('OK') and ctl('folder', 'roms-sd2', 'off').startswith('OK')
          and 'my-rom-library' not in fstate()['folders'] and 'nuubos-roms-sd2' not in fstate()['folders'])
    check('internet on: discovery, no relays', ctl('internet', 'on').startswith('OK')
          and fstate()['options']['globalAnnounceEnabled'] is True and fstate()['options']['relaysEnabled'] is False
          and wait(lambda: 'internet=1' in last() and 'relays=0' in last()))
    check('relays on', ctl('relays', 'on').startswith('OK') and fstate()['options']['relaysEnabled'] is True
          and 'RELAYS=1' in conf() and wait(lambda: 'relays=1' in last()))
    check('internet off also stops relays', ctl('internet', 'off').startswith('OK')
          and fstate()['options']['relaysEnabled'] is False and fstate()['options']['globalAnnounceEnabled'] is False)
    check('folder off removes it', ctl('folder', 'states', 'off').startswith('OK') and 'nuubos-mario-states' not in fstate()['folders'])
    # Existing shares of the user's other devices (user report 2026-10-21).
    check('offered folder in the snapshot, encrypted one not',
          wait(lambda: 'offer=retro-saves\tRetroArch Saves\t%s\tLaptop' % PEER in last() and 'offer=enc-x' not in last()))
    check('folderid default', 'folderid=saves\tnuubos-mario-saves\t0' in last())
    check('use offered folder as saves', ctl('use', 'retro-saves', 'saves').startswith('OK') and 'ID_saves=retro-saves' in conf())
    s = fstate()
    check('existing id on the saves path, shared, own folder removed',
          s['folders'].get('retro-saves', {}).get('path') == users + '/' + U1 + '/saves'
          and any(x['deviceID'] == PEER for x in s['folders']['retro-saves']['devices'])
          and 'nuubos-mario-saves' not in s['folders'])
    check('snapshot: custom id, offer gone', wait(lambda: 'folderid=saves\tretro-saves\t1' in last()
                                                  and 'offer=retro-saves' not in last()))
    check('folder-id with spaces/slash (URL escaped)', ctl('folder', 'states', 'on').startswith('OK')
          and ctl('folder-id', 'states', 'my states/x').startswith('OK')
          and fstate()['folders'].get('my states/x', {}).get('path') == users + '/' + U1 + '/states'
          and 'nuubos-mario-states' not in fstate()['folders'])
    check('same id for two kinds refused', ctl('folder-id', 'screenshots', 'retro-saves').startswith('ERR value'))
    check('history keeps nuubOS ids', ctl('folder-id', 'history', 'x').startswith('ERR value'))
    check('back to own saves folder, the existing one removed', ctl('folder-id', 'saves', '-').startswith('OK')
          and 'ID_saves' not in conf() and 'nuubos-mario-saves' in fstate()['folders']
          and 'retro-saves' not in fstate()['folders'])
    check('decline offer -> device ignoredFolders', ctl('decline', 'zz-music').startswith('OK')
          and any(x['id'] == 'zz-music' for x in fstate()['devices'][PEER].get('ignoredFolders', []))
          and wait(lambda: 'offer=zz-music' not in last()))
    # Folders of the user's choice (Discord 2026-12: only some systems'
    # saves, a port's folder). Never two shares over the same files.
    mine = users + '/' + U1
    check('inside the saves while all the saves sync: refused', ctl('extra-add', 'saves/gba').startswith('ERR overlap')
          and 'EXTRA' not in conf())
    check('saves off', ctl('folder', 'saves', 'off').startswith('OK'))
    os.makedirs(mine + '/saves/gba', exist_ok=True)
    open(mine + '/saves/gba/Game.srm', 'w').write('save')
    check('one system of the saves', ctl('extra-add', 'saves/gba').startswith('OK')
          and 'EXTRA=\tsaves/gba' in conf())
    check('an id with "/" chosen elsewhere: added and removed', ctl('extra-add', 'roms/qa', 'my music/all').startswith('OK')
          and fstate()['folders'].get('my music/all', {}).get('path') == t + '/ud/roms/qa'
          and ctl('extra-remove', 'roms/qa').startswith('OK') and 'my music/all' not in fstate()['folders'])
    x = fstate()['folders'].get('nuubos-mario-x-saves:gba', {})
    check('its folder: path, shared, replaced files kept', x.get('path') == mine + '/saves/gba'
          and any(d['deviceID'] == PEER for d in x['devices']) and x.get('versioning', {}).get('type') == 'trashcan'
          and x.get('type') == 'sendreceive')
    check('where places start', 'place=saves\t%s/saves\n' % mine in last() and 'place=sd2\t%s/sd2\n' % t in last()
          and 'place=music' not in last())
    check('in the snapshot', wait(lambda: 'extra=saves/gba\tnuubos-mario-x-saves:gba\t' in last()))
    check('all the saves again: refused while one system syncs', ctl('folder', 'saves', 'on').startswith('ERR overlap')
          and 'nuubos-mario-saves' not in fstate()['folders'])
    check('a folder inside an extra one refused', ctl('extra-add', 'saves/GBA/x').startswith('ERR overlap'))
    check('a folder beside with the same start accepted', ctl('extra-add', 'saves/gbc').startswith('OK')
          and ctl('extra-add', 'saves/gba2').startswith('OK') and ctl('extra-remove', 'saves/gba2').startswith('OK'))
    check('an existing share on a port\'s folder', ctl('extra-add', 'roms/ports/Some Port/saves', 'port-saves').startswith('OK')
          and fstate()['folders'].get('port-saves', {}).get('path') == t + '/ud/roms/ports/Some Port/saves')
    for bad in ('users', '../state', 'saves/../../x', 'saves', 'roms', 'library/covers', '/etc', 'sd2', 'sd2/roms', 'saves/', 'saves/.stversions', 'appdata/x', 'saves/a//b'):
        check('refused: ' + bad, ctl('extra-add', bad).startswith('ERR value'))
    check('a second folder with the same id refused', ctl('extra-add', 'music', 'port-saves').startswith('ERR value'))
    check('on the SD2 card', ctl('extra-add', 'sd2/roms/gba').startswith('OK')
          and fstate()['folders'].get('nuubos-mario-x-sd2:roms:gba', {}).get('path') == t + '/sd2/roms/gba')
    check('roms-sd2 as a whole refused with it', ctl('folder', 'roms-sd2', 'on').startswith('ERR overlap'))
    check('removed: no longer syncs, the existing share too, files stay',
          ctl('extra-remove', 'roms/ports/Some Port/saves').startswith('OK') and 'port-saves' not in fstate()['folders']
          and all(ctl('extra-remove', p).startswith('OK') for p in ('saves/gba', 'saves/gbc', 'sd2/roms/gba'))
          and not any('-x-' in k for k in fstate()['folders'])
          and open(mine + '/saves/gba/Game.srm').read() == 'save' and 'EXTRA' not in conf())
    check('saves on again', ctl('folder', 'saves', 'on').startswith('OK') and 'nuubos-mario-saves' in fstate()['folders'])
    check('states back to own', ctl('folder-id', 'states', '-').startswith('OK') and ctl('folder', 'states', 'off').startswith('OK'))
    check('ignore', ctl('ignore', NEAR).startswith('OK') and any(x['deviceID'] == NEAR for x in fstate()['ignored']))
    check('remove', ctl('remove', PEER).startswith('OK') and PEER not in fstate()['devices'])
    check('bad device id', ctl('add', '../etc').startswith('ERR device'))
    check('own id refused', ctl('add', MY).startswith('ERR device'))
    check('status text', 'end=1' in ctl('status'))
    set_user(U2)
    check('user switch stops U1 (U2 not enabled)', wait(lambda: 'running=0' in last() and 'enabled=0' in last()))
    check('U2 has no device', ctl('add', PEER).startswith('ERR not-running'))
    set_user(U1)
    check('back to U1 restarts it', wait(lambda: 'ready=1' in last()))
    # Crash: no restart storm.
    open(users + '/' + U1 + '/appdata/syncthing/crash', 'w').write('1')
    subprocess.call(['pkill', '-f', fake])
    check('crash -> failed, not restarted', wait(lambda: 'failed=1' in last() and 'running=0' in last()))
    runs = open(users + '/' + U1 + '/appdata/syncthing/ran').read().count('x')
    time.sleep(1)
    check('no restart loop', open(users + '/' + U1 + '/appdata/syncthing/ran').read().count('x') == runs)
    os.unlink(users + '/' + U1 + '/appdata/syncthing/crash')
    check('enable again clears failed', ctl('enable').startswith('OK') and wait(lambda: 'ready=1' in last()))
    check('disable: still known as set up', ctl('disable').startswith('OK')
          and wait(lambda: 'running=0' in last() and 'enabled=0' in last() and 'setup=1' in last()))
    # Spaces and accents: lowercased ASCII, "-" for punctuation, hex for UTF-8.
    open(state_users + '/' + U1 + '/profile.conf', 'w').write('USER_ID=%s\nUSER_NAME=Ana María\n' % U1)
    check('renamed profile gets its own folder id', ctl('enable').startswith('OK') and wait(lambda: 'ready=1' in last())
          and wait(lambda: 'nuubos-ana-marc3ada-saves' in fstate()['folders']))
    check('old name\'s folders removed (no overlapping paths)', 'nuubos-mario-saves' not in fstate()['folders']
          and 'nuubos-mario-history' not in fstate()['folders'])
    check('disable again', ctl('disable').startswith('OK') and wait(lambda: 'running=0' in last()))
    # Just started, Syncthing does not listen to SIGTERM: Restart waited 10 s.
    open(users + '/' + U1 + '/appdata/syncthing/deaf', 'w').write('1')
    check('enabled, deaf', ctl('enable').startswith('OK') and wait(lambda: 'ready=1' in last()))
    t0 = time.monotonic(); d.terminate(); d.wait(); took = time.monotonic() - t0
    check('ends within 5 s of a deaf Syncthing (%.1f)' % took, took < 5
          and subprocess.call(['pgrep', '-f', fake], stdout=subprocess.DEVNULL) != 0)
finally:
    d.terminate(); d.wait(); subprocess.call(['pkill', '-f', fake]); ns.close(); ls.close()
if fails:
    print(open(t + '/syncd.log').read())
print('[PASS] sync' if not fails else '[FAIL] %d checks' % fails)
sys.exit(1 if fails else 0)
