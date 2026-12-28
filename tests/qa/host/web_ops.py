#!/usr/bin/env python3
"""WEB-OPS: every Web Administration action against the real nuubos-admind
(host build) with fake daemons, tools and D-Bus services.

For every op of api.rs action() (read from the source, so a new op is tested
the day it is added):
  valid    arguments built from its validators (one_of -> first choice,
           int(lo, hi) -> lo, flag -> 1, token/plain -> "qa", ...): HTTP 200
           and exactly the backend named in its arm is called (socket command
           with the literal prefix of its format!, tool, job, D-Bus method);
  invalid  (ops with one_of/int/flag) the first such argument set to a bad
           value: HTTP 409 and no backend call.

  NUUBOS_ADMIND=/path/to/nuubos-admind python3 web_ops.py [--list] [op ...]
Prints ok/FAIL lines and "covered <op>" for COV-1; exit 1 on a failure.
"""
import http.client, json, os, re, shutil, signal, socket, socketserver, subprocess, sys, tempfile, threading, time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(os.path.dirname(HERE)))
API = os.path.join(REPO, 'package/nuubos/nuubos-remote/src/admind/api.rs')


# ----------------------------------------------------------------- parse
def parse_ops():
    src = open(API).read()
    body = re.search(r'pub fn action\(b: &Value\) -> R \{(.*?)\n\}\n', src, re.S).group(1)
    arms, cur = [], None
    for line in body.split('\n'):
        m = re.match(r'\s{8}((?:"[a-z_]+\.[a-z_.]+"\s*\|?\s*)+)=>(.*)', line)
        if m:
            cur = {'ops': re.findall(r'"([a-z_]+\.[a-z_.]+)"', m.group(1)), 'text': m.group(2)}
            arms.append(cur)
        elif cur is not None and line.startswith('         '):
            cur['text'] += '\n' + line
        elif cur is not None and re.match(r'\s{8}(/\*|_ =>|$)', line):
            cur = None if not line.strip() or line.strip().startswith('_') else cur
    return arms


def parse_topics():
    src = open(API).read()
    body = re.search(r'pub fn topic\(t: &str.*?\n\}\n', src, re.S).group(0)
    arms, cur = [], None
    for line in body.split('\n'):
        m = re.match(r'\s{8}"([a-z_]+)" =>(.*)', line)
        if m:
            cur = {'topic': m.group(1), 'text': m.group(2)}
            arms.append(cur)
        elif cur is not None and line.startswith('         '):
            cur['text'] += '\n' + line
    return arms


def topic_query(arm, root):
    q = {}
    for m in re.finditer(r'(one_of|int|token|plain|game_id)?\(?&?q\("([a-z_]+)"\)', arm['text']):
        kind, key = m.group(1), m.group(2)
        q.setdefault(key, '0123456789abcdef' if kind == 'game_id' else 'qa')
    q.update({'games': {'scope': 'recent'}, 'files': {'path': root + '/userdata/roms'}}.get(arm['topic'], {}))
    return q


VALIDATORS = r'(one_of|int|flag|token|plain|game_id|emu_key|settings_key)'


def build_args(arm, root):
    t = arm['text']
    args, bad = {}, None
    for m in re.finditer(VALIDATORS + r'\(&?a\("([a-z_]+)"\)(?:\.trim\(\))?(.*?)\)\??', t):
        kind, key, rest = m.group(1), m.group(2), m.group(3)
        if key in args:
            continue
        if kind == 'one_of':
            choice = re.findall(r'"([^"]*)"', rest)
            args[key] = choice[0] if choice else 'qa'
        elif kind == 'int':
            lo = re.match(r',\s*(-?\d[\d_]*)', rest)
            args[key] = lo.group(1).replace('_', '') if lo else '1'
        elif kind == 'flag':
            args[key] = '1'
        elif kind == 'game_id':
            args[key] = '0123456789abcdef'
        elif kind == 'emu_key':
            args[key] = 'slots'
        elif kind == 'settings_key':
            args[key] = 'core'
        else:
            args[key] = 'qa'
        lenient = 'unwrap_or' in t[m.end():m.end() + 14]  # a bad value falls back on purpose
        if bad is None and kind in ('one_of', 'int', 'flag') and not lenient:
            bad = key
    for key in re.findall(r'a\("([a-z_]+)"\)', t):  # plain reads (a("v") checked by hand)
        args.setdefault(key, 'qa')
    op = arm['op']
    special = {
        'time.set': {'v': '2026-11-30 10:00'},
        'scraper.bulk': {'scope': 'all'},
        'share.add': {'name': 'qa', 'address': '//qa/share', 'user': 'u', 'password': 'p'},
        'files.mkdir': {'dir': root + '/userdata/roms', 'name': 'qa'},
        'files.rename': {'path': root + '/userdata/roms/qa.txt', 'name': 'qb.txt'},
        'files.delete': {'path': root + '/userdata/roms/qa.txt'},
        'files.copy': {'path': root + '/userdata/roms/qa.txt', 'dir': root + '/userdata/bios'},
        'files.move': {'path': root + '/userdata/roms/qa.txt', 'dir': root + '/userdata/bios'},
        'ssh.key.add': {'key': 'ssh-ed25519 AAAAqa qa'},
        'scraper.apikey': {'key': 'qakey'},
        'scraper.game': {'id': '0123456789abcdef', 'mode': ''},
        'display.nightlight.schedule': {'start': '1260', 'end': '420'},
        'zt.join': {'network': '8056c2e21c000001'},
        'zt.leave': {'network': '8056c2e21c000001'},
        'theme.edit': {'id': 'qa', 'json': '{}'},
        'theme.duplicate': {'id': 'qa', 'name': 'QA copy'},
        'theme.export': {'id': 'qa'},
        'theme.import': {'file': 'qa.nuubtheme', 'force': '1'},
        'theme.version_save': {'id': 'qa', 'name': 'Before'},
        'theme.version_restore': {'id': 'qa', 'stamp': '1767000000'},
        'theme.version_remove': {'id': 'qa', 'stamp': '1767000000'},
        'studio.key': {'key': 'menu_up'},
    }
    args.update(special.get(op, {}))
    if op in ('scraper.bulk', 'time.set'):
        bad = None
    return args, bad


def expected(arm, op):
    """(kind, target, prefix) of the backend the arm calls first."""
    t = arm['text']
    # Theme Studio: the arm calls a function of its own (api.rs theme_edit,
    # theme_duplicate, studio_view).
    own = {'theme.edit': ('tool', 'nuubos-themectl', 'edit qa'), 'theme.duplicate': ('tool', 'nuubos-themectl', 'list'),
           'theme.export': ('tool', 'nuubos-themectl', 'export qa'), 'theme.import': ('tool', 'nuubos-themectl', 'import --force qa.nuubtheme'),
           'theme.version_save': ('tool', 'nuubos-themectl', 'version-save qa Before'),
           'theme.version_restore': ('tool', 'nuubos-themectl', 'version-restore qa 1767000000'),
           'theme.version_remove': ('tool', 'nuubos-themectl', 'version-remove qa 1767000000'),
           'studio.view': ('tool', 'nuubos-screenshot', '--quiet')}
    own['sync.extra'] = ('sock', 'syncd', 'EXTRA_ADD\tqa\tqa')  # v=0: EXTRA_REMOVE
    if op in own:
        return own[op]
    if op == 'remote.set':  # svc=ssh: tool; svc=web v=0: later()
        return ('tool', 'nuubos-remotectl', 'set ssh')
    m = re.search(r'\bjob\("([a-z0-9-]+)"|job\(if op == "files.copy" \{ "file-copy" \} else \{ "file-move" \}', t)
    if m:
        kind = m.group(1) or ('file-copy' if op == 'files.copy' else 'file-move')
        return ('sock', 'jobd', 'SUBMIT\t' + kind)
    if op.startswith('ts.'):
        return ('sock', 'tsd', op[3:].upper())
    if op.startswith('zt.'):
        return ('sock', 'ztd', {'zt.join': 'JOIN 8056c2e21c000001', 'zt.leave': 'LEAVE 8056c2e21c000001'}.get(op, op[3:].upper()))
    m = re.search(r'(?:sock_ok|sock_timeout|sock)\("([a-z]+)",\s*(?:&format!\()?(?:if [^{]+\{ )?"([^"{]*)', t)
    if m:
        pre = m.group(2).replace('\\t', '\t')
        if op.startswith('ts.'):
            pre = op[3:].upper()
        return ('sock', m.group(1), pre)
    m = re.search(r'call0\("([A-Za-z]+)",\s*(?:if [^{]+\{ )?"([A-Za-z]+)"', t)
    if m:
        return ('dbus', 'org.nuubOS.' + m.group(1), m.group(2))
    m = re.search(r'(?:tool_ok\(|svc::bin\(|later\()"([a-z-]+)"', t)
    if m:
        return ('tool', m.group(1), '')
    return ('none', '', '')


# ----------------------------------------------------------------- fakes
CALLS = []
LOCK = threading.Lock()


def log(kind, target, text):
    with LOCK:
        CALLS.append((kind, target, text))


def serve_socket(path, name):
    class H(socketserver.StreamRequestHandler):
        def handle(self):
            data = self.rfile.read().decode(errors='replace').rstrip('\n')
            log('sock', name, data)
            if name == 'jobd' and data.startswith('SUBMIT'):
                out = 'OK 7\n'
            else:
                out = 'OK\n'
            self.wfile.write(out.encode())
    srv = socketserver.ThreadingUnixStreamServer(path, H)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    return srv


TOOL = '''#!/bin/sh
in=""; [ -t 0 ] || in="$(cat)"
printf '%s\\t%s\\t%s\\n' "$(basename "$0")" "$*" "${in:+stdin}" >> "$QA_TOOLS_LOG"
# The few answers an action reads back (Theme Studio): a screenshot file,
# one theme in the list (its folder in QA_THEME_DIR), its source.
case "$(basename "$0") $1" in
"nuubos-screenshot --quiet") f="$2/qa-shot.png"; : > "$f"; echo "$f"; exit 0 ;;
"nuubos-themectl list") printf 'theme=qa\\tQA\\t1\\tqa\\tqa\\t%s\\n' "$QA_THEME_DIR"; exit 0 ;;
"nuubos-themectl source") echo '{"format": 2, "id": "qa", "name": "QA"}'; exit 0 ;;
esac
echo OK
'''

DBUS_SVC = r'''
import dbus, dbus.mainloop.glib, sys
from gi.repository import GLib
dbus.mainloop.glib.DBusGMainLoop(set_as_default=True)
bus = dbus.bus.BusConnection(sys.argv[1])
names = [dbus.service.BusName('org.nuubOS.' + s, bus) for s in sys.argv[3:]] if False else None
for s in sys.argv[3:]:
    bus.request_name('org.nuubOS.' + s)
log = open(sys.argv[2], 'a', buffering=1)
def f(conn, msg):
    if msg.get_type() == 1 and (msg.get_destination() or '').startswith('org.nuubOS.'):
        log.write('%s\t%s\n' % (msg.get_destination(), msg.get_member()))
        conn.send_message(dbus.lowlevel.MethodReturnMessage(msg))
        return dbus.lowlevel.HANDLER_RESULT_HANDLED
    return dbus.lowlevel.HANDLER_RESULT_NOT_YET_HANDLED
bus.add_message_filter(f)
print('ready', flush=True)
GLib.MainLoop().run()
'''


class UHTTP(http.client.HTTPConnection):
    def __init__(self, path):
        super().__init__('qa')
        self.upath = path

    def connect(self):
        self.sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.sock.connect(self.upath)


def main():
    admind = os.environ.get('NUUBOS_ADMIND')
    arms = parse_ops()
    for a in arms:
        a['op'] = a['ops'][0]
    ops = [(op, a) for a in arms for op in a['ops']]
    if '--list' in sys.argv:
        print('\n'.join(op for op, _ in ops))
        return 0
    if not admind or not os.access(admind, os.X_OK):
        print('SKIP needs NUUBOS_ADMIND (host build of nuubos-admind)')
        return 77
    want = [x for x in sys.argv[1:] if not x.startswith('-')]
    tmp = tempfile.mkdtemp(prefix='qa-webops-')
    root = tmp + '/root'
    procs = []
    try:
        for d in ('run/nuubos/user', 'state/remote', 'usr/bin', 'usr/sbin', 'userdata/roms', 'userdata/bios', 'media'):
            os.makedirs(os.path.join(root, d), exist_ok=True)
        open(root + '/run/nuubos/user/active', 'w').write('qa\n')
        open(root + '/state/remote/credential', 'w').write('qa00-qa00-qa00\n')
        open(root + '/userdata/roms/qa.txt', 'w').write('qa\n')
        open(root + '/run/nuubos/statusd.state', 'w').write('battery.percent=80\nend=1\n')
        socks = sorted(set(re.findall(r'sock(?:_ok|_timeout)?\("([a-z]+)"', open(API).read())) | {'jobd', 'usersd'})
        for s in socks:
            serve_socket('%s/run/nuubos/%s.sock' % (root, s), s)
        tools = sorted(set(re.findall(r'(?:tool_ok\(|svc::bin\(|later\()"([a-z-]+)"', open(API).read())))
        for t in tools:
            p = root + '/usr/bin/' + t
            open(p, 'w').write(TOOL)
            os.chmod(p, 0o755)
        tools_log = tmp + '/tools.log'
        open(tools_log, 'w').close()
        # Private bus used as the system bus.
        bus = subprocess.Popen(['dbus-daemon', '--session', '--nofork', '--print-address=1', '--address=unix:path=%s/bus' % tmp],
                               stdout=subprocess.PIPE, text=True)
        procs.append(bus)
        addr = bus.stdout.readline().strip()
        dlog = tmp + '/dbus.log'
        open(dlog, 'w').close()
        svcs = sorted(set(re.findall(r'call0\("([A-Za-z]+)"', open(API).read())))
        fake = subprocess.Popen([sys.executable, '-c', DBUS_SVC, addr, dlog] + svcs, stdout=subprocess.PIPE, text=True)
        procs.append(fake)
        fake.stdout.readline()
        theme_dir = root + '/usr/share/nuubos/themes/qa'
        os.makedirs(theme_dir, exist_ok=True)
        open(theme_dir + '/theme.json', 'w').write('{"format": 2, "id": "qa", "name": "QA"}\n')
        env = dict(os.environ, NUUBOS_ROOT=root, DBUS_SYSTEM_BUS_ADDRESS=addr, QA_TOOLS_LOG=tools_log, QA_THEME_DIR=theme_dir)
        asock = root + '/run/nuubos/admin.sock'
        ad = subprocess.Popen([admind, '--socket', asock], env=env, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=open(tmp + '/admind.log', 'w'))
        procs.append(ad)
        for _ in range(50):
            if os.path.exists(asock):
                break
            time.sleep(0.05)

        def req(method, path, body=None, cookie=None):
            c = UHTTP(asock)
            h = {'Host': 'qa', 'Origin': 'https://qa', 'X-NuubOS': '1', 'Content-Type': 'application/json'}
            if cookie:
                h['Cookie'] = cookie
            c.request(method, path, json.dumps(body) if body is not None else None, h)
            r = c.getresponse()
            data = r.read().decode(errors='replace')
            return r.status, data, r.getheader('Set-Cookie') or ''

        st, _, ck = req('POST', '/api/login', {'user': 'root', 'password': 'qa00-qa00-qa00'})
        if st != 200:
            print('FAIL sign-in on the host admind: %s' % st)
            return 1
        cookie = ck.split(';', 1)[0]

        def drain():
            out = []
            with LOCK:
                out += CALLS
                CALLS.clear()
            for line in open(tools_log).read().splitlines():
                n, a, _ = (line.split('\t') + ['', ''])[:3]
                out.append(('tool', n, a))
            open(tools_log, 'w').close()
            for line in open(dlog).read().splitlines():
                n, m = line.split('\t')
                out.append(('dbus', n, m))
            open(dlog, 'w').close()
            return out

        fails = 0
        for op, arm in ops:
            if want and op not in want:
                continue
            a = dict(arm, op=op)
            args, bad = build_args(a, root)
            kind, target, prefix = expected(a, op)
            drain()
            st, data, _ = req('POST', '/api/do', dict(args, op=op), cookie)
            time.sleep(0.02 if kind != 'tool' or 'later(' not in a['text'] else 0.9)
            calls = drain()
            hit = [c for c in calls if c[0] == kind and c[1] == target and c[2].startswith(prefix)]
            if st == 200 and hit:
                print('ok   %s -> %s %s %r' % (op, kind, target, hit[0][2][:60]))
                print('covered web.op:%s' % op)
            else:
                fails += 1
                print('FAIL %s: HTTP %s %s, expected %s %s %r, calls %r' % (op, st, data[:120], kind, target, prefix, calls[:3]))
            if bad:
                st2, data2, _ = req('POST', '/api/do', dict(args, op=op, **{bad: 'qa-invalid'}), cookie)
                calls2 = drain()
                if st2 == 409 and not calls2:
                    print('ok   %s rejects %s=qa-invalid' % (op, bad))
                else:
                    fails += 1
                    print('FAIL %s accepted %s=qa-invalid: HTTP %s, calls %r' % (op, bad, st2, calls2[:3]))
        import urllib.parse
        for arm in parse_topics():
            t = arm['topic']
            if want and 'topic:' + t not in want:
                continue
            if 'call(' in arm['text'] or 'prop(' in arm['text'] or 'proxy(' in arm['text']:
                print('skip topic %s: D-Bus reply, tested on the console (WEB-2)' % t)
                continue
            m = re.search(r'(?:sock|sock_timeout)\("([a-z]+)",\s*(?:&format!\()?"([^"{]*)', arm['text'])
            tm = re.search(r'tool_ok\("([a-z-]+)"', arm['text'])
            exp = ('sock', m.group(1), m.group(2).replace('\\t', '\t')) if m else ('tool', tm.group(1), '') if tm else ('file', '', '')
            drain()
            path = '/api/get?' + urllib.parse.urlencode(dict(topic_query(arm, root), t=t))
            st, data, _ = req('GET', path, None, cookie)
            calls = drain()
            okjson = True
            try:
                json.loads(data)
            except ValueError:
                okjson = False
            hit = exp[0] == 'file' or [c for c in calls if c[0] == exp[0] and c[1] == exp[1] and c[2].startswith(exp[2])]
            if st == 200 and okjson and hit:
                print('ok   topic %s -> %s %s' % (t, exp[0], exp[1]))
                print('covered web.topic:%s' % t)
            else:
                fails += 1
                print('FAIL topic %s: HTTP %s %s, expected %r, calls %r' % (t, st, data[:120], exp, calls[:3]))
        st, _, _ = req('POST', '/api/do', {'op': 'qa.nonexistent'}, cookie)
        if st != 404:
            fails += 1
            print('FAIL unknown op answered %s (want 404)' % st)
        st, _, _ = req('POST', '/api/do', {'op': 'lib.scan'})
        if st not in (401, 403):
            fails += 1
            print('FAIL action without a session answered %s' % st)
        print('%d ops, %d failures' % (len(ops), fails))
        return 1 if fails else 0
    finally:
        for p in procs:
            p.send_signal(signal.SIGTERM)
        for p in procs:
            try:
                p.wait(2)
            except Exception:
                p.kill()
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == '__main__':
    sys.exit(main())
