#!/usr/bin/env python3
"""Does it fit in 128 MB? On the PC, with real limits (a cgroup), no console needed.

  pc-mem.py MAIN_TREE services             memory of each of our C services at rest (QA sandbox)
  pc-mem.py MAIN_TREE game CORE ROM MB...  nuubUI and RetroArch without a GPU inside MB of memory
                                           (0 = no limit; "48+16" = 48 and 16 of compressed swap)
  pc-mem.py MAIN_TREE app MB... -- PROGRAM...  the same for nuubUI and any Wayland program (pc-app.sh)
CORE: a name of pc-cores.sh, or `made-up`. PANEL=WxH (default 752x560, the Mini Flip's).
Files read by the two count too (fresh copies, so that nothing is in the PC's cache already).
"""
import glob, os, re, shlex, shutil, subprocess, sys, time
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))); MIN = ROOT + '/output/minimal'; MAIN = os.path.abspath(sys.argv[1])

def services():
    sys.path.insert(0, ROOT + '/tests/qa/lib'); import sandbox
    from concurrent.futures import ThreadPoolExecutor
    sandbox.TARGET = MAIN + '/output/h700/target'
    def one(n):
        d = sandbox.Daemon(n)
        try:
            d.start(); time.sleep(4); tree = [d.proc.pid]
            for p in tree: tree += [int(x) for t in glob.glob(f'/proc/{p}/task/*/children') for x in open(t).read().split()]
            r = [0, 0]
            for p in tree:
                try:
                    if not os.readlink(f'/proc/{p}/exe').endswith('/qa-daemon'): continue
                    t = open(f'/proc/{p}/smaps_rollup').read(); own = int(re.search(r'Private_Dirty: *(\d+)', t)[1]); rss = int(re.search(r'Rss: *(\d+)', t)[1])
                    r[0] += own; r[1] += rss
                except OSError: pass
            return n, r[0], r[1]
        except Exception as e: return n, 0, str(e)[:60]
        finally:
            try: d.stop()
            except Exception: pass
    names = sorted(os.path.basename(f)[:-2] for f in glob.glob(ROOT + '/package/nuubos/*/src/*d.c') if 'SUBSCRIBE' in open(f, errors='replace').read() or 'nuubos.sock' in open(f, errors='replace').read() or '.sock' in open(f, errors='replace').read())
    total = 0
    with ThreadPoolExecutor(4) as ex:
        for n, own, rss in ex.map(one, names): total += own; print(f'{n:16} own {own / 1024:5.1f} MB   resident {rss / 1024 if isinstance(rss, int) else rss}', flush=True)
    print(f'all: own {total / 1024:.1f} MB')

def stat(cg):
    s = dict(l.split() for l in open(cg + '/memory.stat')); return {k: int(v) for k, v in s.items()}
def game(core, rom, limits, app=None):
    if 'PC_MEM_SCOPE' not in os.environ: # a scope of our own, to be allowed to make cgroups
        os.execvp('systemd-run', ['systemd-run', '--user', '--scope', '-q', '-p', 'Delegate=yes', '-E', 'PC_MEM_SCOPE=1', sys.executable] + sys.argv)
    top = '/sys/fs/cgroup' + open('/proc/self/cgroup').read().strip().split(':')[2]
    os.makedirs(top + '/rest', exist_ok=True); open(top + '/rest/cgroup.procs', 'w').write(str(os.getpid())); open(top + '/cgroup.subtree_control', 'w').write('+memory')
    print(f'{core}, {os.environ.get("PANEL", "752x560")}: MB used by nuubUI + RetroArch (own = cannot be dropped, files = can), read again per second, pictures per second')
    for lim in limits:
        mb, _, swap = lim.partition('+'); cg = f'{top}/ui{lim}'; os.makedirs(cg); fresh = MIN + '/fresh'; shutil.rmtree(fresh, ignore_errors=True); os.makedirs(fresh)
        if mb != '0': open(cg + '/memory.max', 'w').write(str(int(mb) << 20))
        open(cg + '/memory.swap.max', 'w').write(str(int(swap or 0) << 20))
        exe = os.environ.get('PC_EXE') or max((f for f in glob.glob(MIN + '/pc/*') if os.path.isfile(f) and os.path.getsize(f) > 15 << 20), key=os.path.getmtime)
        for a, b in ((exe, 'home'), (MIN + '/retroarch/retroarch', 'ra')) + (() if core == 'made-up' or app else ((f'{MIN}/cores/{core}.so', core + '.so'),)): shutil.copy(a, f'{fresh}/{b}')
        env = {**os.environ, 'PC_CGROUP': cg, 'PC_RA': fresh + '/ra', 'RA_CFG': 'fps_show = "true"'}
        if core != 'made-up' and not app: env.update(PC_LIB=f'{fresh}/{core}.so', PC_ROM=os.path.abspath(rom))
        out = '/tmp/pc-mem'; shutil.rmtree(out, ignore_errors=True)
        sub = subprocess.Popen([sys.executable, ROOT + '/proto/minimal/pc-run.py', MAIN, '-b', fresh + '/home', '-p', os.environ.get('PANEL', '752x560'), '-o', out,
            'wait:5', 'menu_right*3', 'wait:4', f'sh:{ROOT}/proto/minimal/' + (f'pc-app.sh 9 {shlex.join(app)}' if app else 'pc-ra.sh 9'), 'wait:8', 'shot:game', 'wait:4', 'menu_right*2', 'shot:back'], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        t0 = time.time(); r = {}
        while not os.path.exists(out + '/log') and time.time() < t0 + 20: time.sleep(.05)
        t0 = time.time(); line = f'  limit {lim:>6}:'
        for when, what in ((8, 'Home'), (14, 'game')):
            time.sleep(max(0, t0 + when - time.time())); a = stat(cg); time.sleep(2); b = stat(cg)
            again = (b['workingset_refault_file'] + b.get('workingset_refault_anon', 0) - a['workingset_refault_file'] - a.get('workingset_refault_anon', 0)) * 4 / 1024 / 2
            line += f' {what} own {(b["anon"] + b["shmem"] + b["kernel"]) >> 20}, files {(b["file"] - b["shmem"]) >> 20}, swap {int(open(cg + "/memory.swap.current").read()) >> 20}, again {again:.1f};'
        sub.wait(); ev = dict(l.split() for l in open(cg + '/memory.events'))
        ra = open(out + '/ra.log', errors='replace').read() if os.path.exists(out + '/ra.log') else ''
        fps = re.findall(r'Average monitor Hz: ([\d.]+)|(\d+\.\d+) (?:fps|FPS)', ra)
        line += f' killed {ev["oom_kill"]}, shots {" ".join(sorted(os.path.basename(f)[:-4] for f in glob.glob(out + "/*.ppm")))}, peak {int(open(cg + "/memory.peak").read()) >> 20}'; print(line, flush=True)
        subprocess.run(['rm', '-rf', out + '/ra.in', f'{out}-{core}-{lim}']); os.rename(out, f'{out}-{core}-{lim}'); os.rmdir(cg)
if sys.argv[2] == 'services': services()
elif sys.argv[2] == 'app': k = sys.argv.index('--'); game(os.path.basename(sys.argv[k + 1]), None, sys.argv[3:k] or ['0'], sys.argv[k + 1:])
else: game(sys.argv[3], sys.argv[4], sys.argv[5:] or ['0'])
