#!/usr/bin/env python3
"""nuubUI of pc-build.sh on a made-up display of this PC, with made-up services
(sockets that say what the real ones would) and measured: memory, wakeups, CPU.
Nothing is shown and nothing of the PC is touched (bubblewrap).

  pc-run.py MAIN_TREE [-p WxH] [-g GAMES] [-t THEME] [-w DIR] [-l SECONDS] [-u USER] [-e NAME=VALUE] [-o DIR] [STEP ...]
  -w DIR: the caches of warm.rs, kept there between runs; -l SECONDS: the services but
  inputd and statusd come up that late (/run/nuubos/booting until then); -u USER: who is signed in
  STEP: a button (menu_right), button*N, button~N (N presses 60 ms apart),
        wait:SECONDS, measure:NAME[:SECONDS], shot:NAME, tv, panel, raw:LINE (to the display)
        sh:COMMAND (here, with $PID, $OUT, $TMP), menu:BUTTON (sent to the Quick Menu)
"""
import argparse, fcntl, glob, os, random, shutil, signal, socket, subprocess, sys, tempfile, threading, time
a = argparse.ArgumentParser()
a.add_argument('main'); a.add_argument('-p', default='720x720'); a.add_argument('-g', type=int, default=60)
a.add_argument('-t', default='nuubos'); a.add_argument('-e', action='append', default=[]); a.add_argument('-o', default='/tmp/pc-run')
a.add_argument('-w', default=''); a.add_argument('-l', type=float, default=0); a.add_argument('-u', default='qa'); a.add_argument('-b', default=''); a.add_argument('steps', nargs='*')
o = a.parse_args()
# One at a time: the GPU's framebuffer numbers are shared, shot: tells ours by them.
only = open('/tmp/pc-run.lock', 'w'); fcntl.flock(only, fcntl.LOCK_EX)
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUT = ROOT + '/output/minimal'; T = os.path.abspath(o.main) + '/output/h700/target'
exe = os.path.abspath(o.b or OUT + '/target-pc/x86_64-unknown-linux-gnu/release/nuubui-home')
tmp = tempfile.mkdtemp(prefix='pc-run-'); os.makedirs(o.o, exist_ok=True)
for d in ('run/nuubos', 'state/config', 'userdata/covers', 'share/nuubos', 'tmp'): os.makedirs(f'{tmp}/{d}')
covers = sorted(glob.glob(ROOT + '/tools/ui-shot/covers/*.png'))
for i in range(o.g): shutil.copy(covers[i % len(covers)], f'{tmp}/userdata/covers/{i}.png')
SYS = [('snes', 'Super System', 'c03838'), ('gb', 'Handheld', '38c058'), ('megadrive', 'Mega System', '3868c0'), ('psx', 'Disc System', '8038c0'), ('nes', 'First System', 'c07038')]
def game(i): return f'game={i:08x}\t{SYS[i % 5][0]}\tGame number {i}\t/userdata/covers/{i}.png\t{(700, 1000, 1400)[i % 3]}\t{1766000000 - i * 9000}\t{i * 600}\t1\t1\t\t\t\t'
def library():
    s = 'user=qa\nscanning=0\nscan_new=0\n'
    for i in range(min(12, o.g)): s += game(i).replace('game=', 'recent=', 1) + '\n'
    for n, (i, name, c) in enumerate(SYS): s += f'system={i}\t{name}\t{o.g // 5}\t1000\t#{c}\t/usr/share/nuubos/systems/{i}.png\t' + '\t'.join(f'/userdata/covers/{k * 5 + n}.png' for k in range(4) if k * 5 + n < o.g) + '\n'
    return s + 'end=1\n'
HOME, MENU, ALL = [], [], []
def answer(name, c):
    if name == 'usersd': return 'active=qa\nlogin_mode=auto\ndefault_user=qa\nlast_user=qa\nsetup_complete=1\nselection_required=0\nswitch_requested=0\nuser=qa\tQA\t\t\t1\t1\nend=1\n'
    if name == 'regionald': return 'timezone=UTC\nautomatic_time=1\nkeyboard_layout=us\nlast_sync=1\nlocal_date=2026-12-24\nlocal_time=10:00\n'
    if name == 'localizationd': return 'language=en\navailable=en it\n'
    if name == 'libraryd':
        if c.startswith(('GAMES', 'SEARCH')): return 'sort=title\n' + '\n'.join(map(game, range(o.g))) + '\nend=1\n'
        return library()
    if name in ('emud', 'portsd', 'streamd', 'termd', 'webd', 'mediad'): return 'state=idle\nrunning=0\nend=1\n'
    return ''
def serve(name):
    s = socket.socket(socket.AF_UNIX); s.bind(f'{tmp}/run/nuubos/{name}.sock'); s.listen(64)
    def one(k):
        try:
            if name == 'statusd': ALL.append(k); return
            c = k.recv(4096).decode(errors='replace').strip()
            if name == 'inputd':
                ALL.append(k); (HOME if 'HOME' in c else MENU if 'QUICK' in c else ALL).append(k)
                if 'SUBSCRIBE' not in c: k.sendall(b'OK\n'); k.close()
                return
            k.sendall(answer(name, c).encode())
            if c.startswith('SUBSCRIBE'): ALL.append(k)
            else: k.close()
        except OSError: pass
    def loop():
        while True: threading.Thread(target=one, args=(s.accept()[0],), daemon=True).start()
    threading.Thread(target=loop, daemon=True).start()
os.makedirs(tmp + '/run/nuubos/user', exist_ok=True); open(tmp + '/run/nuubos/user/active', 'w').write(o.u + '\n')
if o.w: os.makedirs(o.w, exist_ok=True); shutil.copytree(o.w, tmp + '/state/warm')
if o.l: open(tmp + '/run/nuubos/booting', 'w').close()
NAMES = 'usersd regionald localizationd libraryd emud portsd streamd termd webd mediad statusd inputd systemd audiod notifyd imed rumbled castd syncd tsd ztd'.split()
def services():
    first = ['inputd', 'statusd'] # as S05nuubos-ui-first
    for n in first: serve(n)
    time.sleep(o.l)
    for n in NAMES:
        if n not in first: serve(n)
    if o.l: os.unlink(tmp + '/run/nuubos/booting')
threading.Thread(target=services, daemon=True).start() if o.l else services()
os.makedirs(tmp + '/run/dbus')
open(tmp + '/bus.conf', 'w').write(f'''<busconfig><type>session</type><listen>unix:path={tmp}/run/dbus/system_bus_socket</listen><auth>EXTERNAL</auth>
<policy context="default"><allow send_destination="*" eavesdrop="true"/><allow eavesdrop="true"/><allow own="*"/><allow user="*"/></policy></busconfig>''')
bus = subprocess.Popen(['dbus-daemon', '--nofork', '--config-file=' + tmp + '/bus.conf'], stderr=subprocess.DEVNULL)
os.mkfifo(tmp + '/run/pc'); os.mkfifo(tmp + '/run/nuubos/ui-control')
w, h = o.p.split('x')
card = next(c for c in sorted(glob.glob('/dev/dri/card*')) if 'i915' in os.path.realpath(f'/sys/class/drm/{os.path.basename(c)}/device/driver') or len(glob.glob('/dev/dri/card*')) == 1)
box = ['bwrap', '--unshare-net', '--unshare-ipc', '--die-with-parent', '--ro-bind', '/usr', '/usr', '--overlay-src', '/usr/share', '--overlay-src', tmp + '/share', '--ro-overlay', '/usr/share',
       '--ro-bind', T + '/usr/share/nuubos', '/usr/share/nuubos', '--ro-bind', T + '/usr/share/fonts', '/usr/share/fonts', '--symlink', 'usr/lib', '/lib', '--symlink', 'usr/lib', '/lib64', '--symlink', 'usr/bin', '/bin', '--symlink', '../run', '/var/run',
       '--ro-bind', T + '/etc/fonts', '/etc/fonts', '--ro-bind', '/etc/ld.so.cache', '/etc/ld.so.cache', '--proc', '/proc', '--dev', '/dev', '--dev-bind', card, '/dev/dri/card0',
       '--bind', tmp + '/run', '/run', '--bind', tmp + '/state', '/state', '--bind', tmp + '/userdata', '/userdata', '--bind', tmp + '/tmp', '/tmp', '--ro-bind', OUT, OUT, '--clearenv']
env = {'PATH': '/usr/bin', 'LD_LIBRARY_PATH': OUT + '/pc', 'NUUBOS_UI_OUTPUT': 'kms', 'PC_CONTROL': '/run/pc', 'PC_PANEL': o.p, 'NUUBOS_UI_STATS': '1', 'XDG_RUNTIME_DIR': '/run', 'HOME': '/tmp', 'LANG': 'C.UTF-8'}
if o.w: env['NUUBOS_UI_WARM'] = '/state/warm'
env.update(e.split('=', 1) for e in o.e)
for k, v in env.items(): box += ['--setenv', k, v]
open(o.o + '/log', 'w').close(); log = open(o.o + '/log', 'a')
def join(): # pc-mem.py: its limit counts nuubUI and the game, not these services
    if os.environ.get('PC_CGROUP'): open(os.environ['PC_CGROUP'] + '/cgroup.procs', 'w').write(str(os.getpid()))
p = subprocess.Popen(box + env.get('PC_WRAP', '').split() + [exe], stdout=log, stderr=log, preexec_fn=join)
def find():
    for d in glob.glob('/proc/[0-9]*'):
        try:
            if os.readlink(d + '/exe') == exe and int(open(d + '/stat').read().rsplit(')', 1)[1].split()[1]) != 0 and os.path.getmtime(d) >= t0 - 1: return int(d[6:])
        except OSError: pass
t0 = time.time(); pid = None
while not pid and time.time() < t0 + 10 and p.poll() is None: pid = find(); time.sleep(.05)
def tell(line):
    with open(tmp + '/run/pc', 'w') as f: f.write(line + '\n')
def press(b, menu=False):
    for k in (MENU if menu else HOME):
        try:
            k.sendall(f'EVENT 1 {b} pressed\n'.encode()); k.sendall(f'EVENT 1 {b} released\n'.encode())
        except OSError: pass
def state():
    r = dict(l.split(':', 1) for l in open(f'/proc/{pid}/smaps_rollup') if ':' in l and 'kB' in l)
    kb = lambda k: int(r[k].split()[0])
    t = {}
    for d in glob.glob(f'/proc/{pid}/task/*'):
        try:
            n = open(d + '/comm').read().strip(); s = open(d + '/status').read(); c = open(d + '/schedstat').read().split()
            sw = sum(int(l.split()[1]) for l in s.splitlines() if 'ctxt_switches' in l)
            x = t.setdefault(n, [0, 0, 0]); x[0] += 1; x[1] += sw; x[2] += int(c[0]) / 1e6
        except OSError: pass
    return kb('Pss'), kb('Anonymous'), t
def measure(name, seconds):
    a = state(); time.sleep(seconds); b = state()
    line = f'{name}: PSS {b[0] / 1024:.1f} MB, own {b[1] / 1024:.1f} MB, threads {sum(v[0] for v in b[2].values())}; per second:'
    for k, v in sorted(b[2].items(), key=lambda x: -(x[1][1] - a[2].get(x[0], [0, 0, 0])[1])):
        was = a[2].get(k, [0, 0, 0])
        if v[1] - was[1]: line += f' {k} {(v[1] - was[1]) / seconds:.1f} wakes {(v[2] - was[2]) / seconds:.1f} ms;'
    print(line, flush=True)
try:
    for s in o.steps:
        if p.poll() is not None: break
        if s.startswith('wait:'): time.sleep(float(s[5:]))
        elif s.startswith('measure:'): f = s.split(':'); measure(f[1], float(f[2]) if len(f) > 2 else 5)
        elif s.startswith('shot:'): 
            tell('shot /run/shot.ppm'); late = time.time() + 5
            while not os.path.exists(tmp + '/run/shot.ppm') and time.time() < late: time.sleep(.05)
            shutil.move(tmp + '/run/shot.ppm', f'{o.o}/{s[5:]}.ppm')
        elif s.startswith('sh:'): subprocess.run(s[3:], shell=True, env={**os.environ, 'PID': str(pid), 'OUT': o.o, 'TMP': tmp})
        elif s in ('tv', 'panel'): tell(s)
        elif s.startswith('raw:'): tell(s[4:])
        elif s.startswith('menu:'): press(s[5:], True)
        else:
            b, n, gap = (s.split('~')[0], int(s.split('~')[1]), .06) if '~' in s else (s.split('*')[0], int(s.split('*')[1]), .3) if '*' in s else (s, 1, .1)
            for _ in range(n): press(b); time.sleep(gap)
    if p.poll() is not None: print('ended by itself, code', p.returncode)
finally:
    if pid and p.poll() is None: os.kill(pid, signal.SIGKILL)
    if o.w: shutil.copytree(tmp + '/state/warm', o.w, dirs_exist_ok=True)
    p.wait(); bus.kill(); bus.wait(); log.close(); shutil.rmtree(tmp, ignore_errors=True)
