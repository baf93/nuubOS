#!/usr/bin/env python3
# Host test: where the web administration's Add Games puts dropped files
# (pages.js placeGames), run in the headless browser WEB-H uses. The
# console's own import has the same rules (nuubos-library/tests/import.py).
# Run: python3 package/nuubos/nuubos-remote/tests/add-games.py
import glob, html, json, os, shutil, subprocess, sys, tempfile

here = os.path.dirname(os.path.abspath(__file__))
pkg = os.path.join(here, '..', '..')
chrome = os.environ.get('QA_CHROME') or shutil.which('chromium') or shutil.which('chromium-browser') or \
    shutil.which('google-chrome') or \
    (sorted(glob.glob(os.path.expanduser('~/.cache/ms-playwright/*/*/chrome-headless-shell'))) or [''])[-1]
if not os.access(chrome, os.X_OK):
    print('[SKIP] add-games: no headless Chromium (set QA_CHROME)'); sys.exit(0)

js = open(os.path.join(here, '..', 'src', 'web', 'www', 'pages.js')).read()
part = js[js.index('const extOf ='):js.index('async function addGames(')]
reg = []
for l in open(os.path.join(pkg, 'nuubos-library', 'src', 'systems.conf')):
    f = l.rstrip('\n').split('|')
    if l.startswith('#') or len(f) < 7: continue
    reg.append({'id': f[0], 'name': f[1], 'folder': f[2], 'extensions': f[3], 'aliases': f[6]})
FILES = {   # dropped path -> where it goes below the games folder
    'My Games/Monkey/MONKEY.000': 'scummvm/Monkey', 'My Games/Monkey/MONKEY.001': 'scummvm/Monkey',
    'My Games/Monkey/extra/a.txt': 'scummvm/Monkey/extra',
    'Quest/RESOURCE.MAP': 'scummvm/Quest', 'Quest/SIERRA.EXE': 'scummvm/Quest',
    'Queen/q.scummvm': 'scummvm/Queen',
    'Other/zelda.gba': 'gba/Other',
    'roms/snes/Mario.sfc': 'snes',
    'Split/a.000': None,        # half of a pair: a split archive, asked
}
page = '''<!doctype html><meta charset="utf-8"><pre id="out"></pre><script>
const LANG = 'en', T = (k) => k, choose = async () => '';
%s
const FILES = %s, REG = %s;
placeGames(FILES.map((p) => ({ file: new File(['x'], p.split('/').pop()), rel: p.split('/').slice(0, -1).join('/') })), REG, '')
  .then((r) => { out.textContent = JSON.stringify({ files: r.files.map((f) => [f.file.name, f.dir]), skipped: r.skipped }); },
        (e) => { out.textContent = 'ERR ' + e; });
</script>''' % (part, json.dumps(list(FILES)), json.dumps(reg))
with tempfile.TemporaryDirectory() as t:
    open(t + '/p.html', 'w').write(page)
    dom = subprocess.run([chrome, '--no-sandbox', '--headless', '--virtual-time-budget=3000', '--user-data-dir=' + t + '/profile',
                          '--dump-dom', 'file://' + t + '/p.html'], capture_output=True, text=True, timeout=60).stdout
got = html.unescape(dom.split('<pre id="out">')[1].split('</pre>')[0]) if '<pre id="out">' in dom else dom
try:
    got = json.loads(got)
except ValueError:
    print('[FAIL] add-games:', got[:400]); sys.exit(1)
want = sorted([p.split('/')[-1], '/' + d] for p, d in FILES.items() if d is not None)
if sorted(got['files']) != want or got['skipped'] != 1:
    print('[FAIL] add-games\n want', want, '\n  got', sorted(got['files']), got['skipped']); sys.exit(1)
print('[PASS] add-games')
