#!/bin/sh
# Host test: on every screen shape the Home rows of a built-in theme end at
# nuubOS's bottom bar (home.slint takes the small difference away) or well
# above it: a thin strip of the background showed between the fade of the
# rows and the bar (Jingle on a TV, 2026-12-27).
# Run: sh package/nuubos/nuubos-themes/tests/rows-bar.sh [COMPILER]
HERE="$(cd "$(dirname "$0")" && pwd)"
OUT="$HERE/../../../../output/h700/host/bin/nuubos-theme-build"
[ -x "$OUT" ] || OUT="$HERE/../../../../.cache/nuubos/themec-target/release/nuubos-theme-build"
BUILD="${1:-$OUT}"
[ -x "$BUILD" ] || { echo "[SKIP] rows-bar: no compiler at $BUILD"; exit 0; }
T="$(mktemp -d)"
trap 'rm -rf "${T:?}"' EXIT
for d in "$HERE/../src/themes"/*/; do
    "$BUILD" --themes "$HERE/../src/themes" "$d" "$T/$(basename "$d")" >/dev/null || { echo "[FAIL] compile $d"; exit 1; }
done
python3 -I - "$T" "$HERE/../../nuubui-home/src/ui/home.slint" <<'EOF'
import glob, os, re, sys
src = open(sys.argv[2], encoding='utf-8').read()
bar = re.search(r'home-bar-y: root\.height - (\d+)px;', src)
near = re.search(r'home-bar-near: (\d+)px \+ max\(0px, root\.height \* (\d+) / (\d+) - (\d+)px\);', src)
if not bar or not near or '<= root.home-bar-near' not in src:
    sys.exit('[FAIL] home.slint: the end of the rows is worked out in another way, update this test')
b, (n, a, c, d) = int(bar[1]), map(int, near.groups())
fails = seen = 0
for shape, h in (('4x3', 480), ('3x2', 480), ('1x1', 640), ('16x9', 720)):
    for f in glob.glob(f'{sys.argv[1]}/*/layout-{shape}.tsv'):
        els, rows, own = {}, None, False
        for l in open(f, encoding='utf-8'):
            p = l.rstrip('\n').split('\t')
            if p[0] == 'E' and p[1] == 'home' and p[4] == 'list':
                els[p[2]] = float(p[6]) + float(p[8])
            if p[0] == 'P' and p[1:3] == ['home', p[2]] and p[3:5] == ['bind', 'rows']:
                rows = p[2]
        if rows not in els:
            continue
        seen += 1
        gap = abs(h - b - els[rows])
        limit = n + max(0, h * a / c - d)
        if limit < gap < 80:
            print(f'[FAIL] {os.path.basename(os.path.dirname(f))} {shape}: {gap:.0f} px between the rows and the bar'); fails = 1
if not seen:
    print('[FAIL] no theme with rows found'); fails = 1
sys.exit(fails)
EOF
