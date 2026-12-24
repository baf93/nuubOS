#!/usr/bin/env python3
"""Product surface inventory for COV-1 (docs/dev/qa.md "Coverage").

Prints one item per line, extracted from the code so that a new feature
appears here by itself:
  web.topic:<t>          GET /api/get?t=<t> (admind api.rs)
  web.op:<op>            POST /api/do {op} (admind api.rs)
  daemon:<name>:<CMD>    socket command of a C daemon (package/nuubos/*/src/*d.c)
  service:<S..name>      init script of a package
  core:<file>            libretro core in the image (tests/qa/expect/cores.txt)
  system:<id>            system of the registry (systems.conf)

  inventory.py [--covered|--debt]   --covered: also print "item<TAB>tests" using the
                             "# covers:" headers of tests/qa and coverage/extra.map
"""
import fnmatch, glob, os, re, sys

QA = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REPO = os.path.dirname(os.path.dirname(QA))
P = lambda *a: os.path.join(REPO, *a)


def items():
    out = set()
    api = open(P('package/nuubos/nuubos-remote/src/admind/api.rs')).read()
    topic = re.search(r'pub fn topic\(.*?\n}\n', api, re.S)
    for t in re.findall(r'^\s+"([a-z_]+)" =>', topic.group(0) if topic else '', re.M):
        out.add('web.topic:' + t)
    act = re.search(r'pub fn action\(.*?\n}\n', api, re.S)
    for arm in re.findall(r'^\s{8}((?:"[a-z_]+\.[a-z_.]+"\s*\|?\s*)+)=>', act.group(0) if act else '', re.M):
        for op in re.findall(r'"([a-z_]+\.[a-z_.]+)"', arm):
            out.add('web.op:' + op)
    cfg = P('output/h700/.config')
    enabled = open(cfg).read().split('\n') if os.path.exists(cfg) else None
    for f in glob.glob(P('package/nuubos/*/src/*d.c')):
        name = os.path.basename(f)[:-2]
        pkg = os.path.basename(os.path.dirname(os.path.dirname(f))).upper().replace('-', '_')
        if enabled is not None and ('BR2_PACKAGE_%s=y' % pkg) not in enabled:
            continue
        src = open(f, encoding='utf-8', errors='replace').read()
        # Only comparisons of the received command (replies of RetroArch,
        # wpa_supplicant or BlueZ are compared in other variables).
        for c in set(re.findall(r'(?:strn?cmp|starts_with|cmd_is|is)\((?:line|command|cmd|verb|op|l), ?"([A-Z][A-Z0-9_]{2,})(?=[" ]|\\t)', src)):
            if not c.endswith('_'):  # prefix match of longer commands
                out.add('daemon:%s:%s' % (name, c))
    # Second source: what clients send. Each package's *ctl.c talks to the
    # daemon of the same package; admind names the socket.
    daemons = {i.split(':')[1] for i in out if i.startswith('daemon:')}
    for f in glob.glob(P('package/nuubos/*/src/*d.c')):
        name = os.path.basename(f)[:-2]
        if name not in daemons and not any(name == os.path.basename(x)[:-2] for x in []):
            pass
    for ctl in glob.glob(P('package/nuubos/*/src/*ctl.c')):
        ds = [os.path.basename(x)[:-2] for x in glob.glob(os.path.join(os.path.dirname(ctl), '*d.c'))]
        ds = [d for d in ds if d in daemons]
        if len(ds) != 1:
            continue
        src = open(ctl, encoding='utf-8', errors='replace').read()
        if '%s.sock' % ds[0] not in src:  # it talks to something else (Jellyfin, notifyd, ...)
            continue
        for c in set(re.findall(r'"([A-Z][A-Z0-9_]{2,})(?=\\t|\\n|"| )', src)):
            if c not in ('ERR', 'OK', 'END') and not c.endswith('_'):
                # A word of a prefixed command ("APP_%s" + "CHECK"): the
                # daemon's APP_CHECK is the item, not CHECK.
                if 'daemon:%s:%s' % (ds[0], c) not in out and any(i.startswith('daemon:%s:' % ds[0]) and i.endswith('_' + c) for i in out):
                    continue
                out.add('daemon:%s:%s' % (ds[0], c))
    for d, c in re.findall(r'sock(?:_ok|_timeout)?\("([a-z]+)",\s*(?:&format!\()?"([A-Z][A-Z0-9_]{2,})', api):
        if d in daemons:
            out.add('daemon:%s:%s' % (d, c))
    for s in glob.glob(P('package/nuubos/*/src/S[0-9][0-9]*')):
        pkg = os.path.basename(os.path.dirname(os.path.dirname(s))).upper().replace('-', '_')
        cfg = P('output/h700/.config')
        if os.path.exists(cfg) and ('BR2_PACKAGE_%s=y' % pkg) not in open(cfg).read().split('\n'):
            continue
        out.add('service:' + os.path.basename(s))
    # UI: every Settings view the product can show (home.slint + Home's Rust).
    home = P('package/nuubos/nuubui-home/src')
    slint = open(os.path.join(home, 'ui/home.slint'), encoding='utf-8').read()
    rs = ''.join(open(f, encoding='utf-8').read() for f in glob.glob(os.path.join(home, 'src/*.rs')))
    views = set(re.findall(r'settings-view == (\d+)', slint))
    views |= set(re.findall(r'(?:navigate_settings_view\(&?\w+, *|set_settings_view\()(\d+)\)', rs))
    views |= set(re.findall(r'const \w*VIEW\w*: i32 = (\d+)', rs))
    for v in views:
        out.add('ui.view:%s' % v)
    for c in open(os.path.join(QA, 'expect/cores.txt')).read().split():
        out.add('core:' + c)
    reg = P('package/nuubos/nuubos-library/src/systems.conf')
    for line in open(reg, encoding='utf-8'):
        if line.strip() and not line.startswith('#'):
            # A variant (8th field = parent: Famicom, SNES Hacks...) is a
            # folder of its parent, covered by nuubos-library/tests/variants.py.
            f = line.rstrip('\n').split('|')
            if len(f) >= 8 and f[7]:
                continue
            out.add('system:' + re.split(r'[\t|=:,; ]', line.strip())[0])
    skip = set()
    for line in open(os.path.join(QA, 'coverage/not-items.txt'), encoding='utf-8'):
        line = line.split('#', 1)[0].strip()
        if line:
            skip.add(line)
    return sorted(out - skip)


def coverage():
    pats = []  # (pattern, test id)
    for f in glob.glob(os.path.join(QA, '*', '*.sh')) + glob.glob(os.path.join(QA, 'host', 'd_*.py')):
        tid = os.path.basename(f).rsplit('.', 1)[0]
        for line in open(f, encoding='utf-8'):
            if line.startswith('# covers:'):
                pats += [(p, tid) for p in line[9:].split()]
    # Package host tests (run by HOST-1): a daemon command they send counts.
    cmds = {}
    for i in items():
        if i.startswith('daemon:'):
            cmds.setdefault(i.split(':')[2], []).append(i)
    for f in glob.glob(P('package/nuubos/*/tests/*')):
        if not f.endswith(('.py', '.sh')):
            continue
        tag = 'HOST-1/' + os.path.basename(os.path.dirname(os.path.dirname(f))).replace('nuubos-', '') + '/' + os.path.basename(f)
        src = open(f, encoding='utf-8', errors='replace').read()
        for tok in set(re.findall(r'["\']([A-Z][A-Z0-9_]{2,})(?:\\t|\\n|["\'])', src)):
            pats += [(i, tag) for i in cmds.get(tok, [])]
    # Test games: a system with one in fixtures/roms.tsv is launched by EMU-4
    # on every rc run; EMU-2 tries every bundled core of such a system.
    fx = set()
    for line in open(os.path.join(QA, 'fixtures/roms.tsv'), encoding='utf-8'):
        if line.strip() and not line.startswith('#'):
            f = line.split('\t')
            # A game that needs a copyrighted BIOS is skipped on consoles
            # without it: it counts only once BIOS-equipped runs are tracked.
            if len(f) > 5 and 'needs the' in f[5] and 'BIOS' in f[5] or 'needs the C64 ROMs' in line:
                continue
            fx.add(f[0])
    # Self-built test ROMs (fixtures/src, our own code), built by src/build.sh.
    fx |= set(re.findall(r'\$\(OUT\)/(\w+)/', open(os.path.join(QA, 'fixtures/src/Makefile')).read()))
    # Amiga: without a Kickstart (copyrighted) emud uses AROS, which does not
    # run our boot block: EMU-4 sees the core start, not our disk run. Like
    # the games that need a BIOS, counted once a Kickstart run is tracked.
    fx.discard('amiga')
    pats += [('system:' + x, 'EMU-4') for x in fx]
    for line in open(P('package/nuubos/nuubos-emulation/src/cores.conf'), encoding='utf-8'):
        f = line.strip().split('|')
        if len(f) >= 2 and f[0] in fx and not line.startswith('#'):
            pats += [('core:%s_libretro.so' % c, 'EMU-2') for c in f[1].split(',') if c]
    # UI-H renders every ui-shot scene: the views ui-shot sets are covered.
    shot = open(P('tools/ui-shot/src/main.rs'), encoding='utf-8').read()
    pats += [('ui.view:' + v, 'UI-H') for v in set(re.findall(r'set_settings_view\((\d+)\)', shot))]
    extra = os.path.join(QA, 'coverage/extra.map')
    if os.path.exists(extra):
        for line in open(extra, encoding='utf-8'):
            line = line.split('#', 1)[0].split()
            if len(line) >= 2:
                pats += [(p, line[0]) for p in line[1:]]
    return pats


if __name__ == '__main__':
    its = items()
    if '--debt' in sys.argv:  # today's uncovered items: the new debt.txt
        pats = coverage()
        print('\n'.join(i for i in its if not any(fnmatch.fnmatchcase(i, p) for p, _ in pats)))
        sys.exit(0)
    if '--covered' not in sys.argv:
        print('\n'.join(its))
        sys.exit(0)
    pats = coverage()
    for i in its:
        print('%s\t%s' % (i, ','.join(sorted({t for p, t in pats if fnmatch.fnmatchcase(i, p)}))))
