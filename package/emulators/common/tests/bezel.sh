#!/bin/sh
# Host test: where a theme's border puts its picture and the nuubOS word
# (nuubos_bezel_render.h), its lights and its ground; nuubOS's own borders carry
# no word (user, 2026-12-26). A theme that decorates the sides showed neither on a
# square screen, where all the room is under the picture (2026-12-26).
# Run: sh package/emulators/common/tests/bezel.sh [OUT_DIR: keep the pictures, .ppm]
HERE="$(cd "$(dirname "$0")" && pwd)"
SHADERS="$HERE/../../../nuubos/nuubos-emulation/src/shaders"
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
mkdir -p "$T/formats"
echo '#include <stdbool.h>' > "$T/boolean.h"
cat > "$T/formats/image.h" <<'EOC'
#include <stdint.h>
struct texture_image { unsigned width, height; uint32_t *pixels; bool supports_rgba; };
bool image_texture_load(struct texture_image *im, const char *path);
void image_texture_free(struct texture_image *im);
EOC
cat > "$T/t.c" <<'EOC'
#include <boolean.h>
#include <formats/image.h>
#include "nuubos_bezel_render.h"
/* W-H-COLOUR.box, one flat colour; else a raw file: "W H\n" and ARGB. */
bool image_texture_load(struct texture_image *im, const char *path)
{
    const char *n = strrchr(path, '/') ? strrchr(path, '/') + 1 : path;
    uint32_t c;
    FILE *f;
    bool ok;
    if (sscanf(n, "%u-%u-%x.box", &im->width, &im->height, &c) == 3) {
        im->pixels = malloc(im->width * im->height * 4);
        for (unsigned i = 0; i < im->width * im->height; i++) im->pixels[i] = c;
        return true;
    }
    if (!(f = fopen(path, "rb"))) return false;
    ok = fscanf(f, "%u %u", &im->width, &im->height) == 2 && fgetc(f) == '\n' &&
         (im->pixels = malloc(im->width * im->height * 4)) &&
         fread(im->pixels, 4, im->width * im->height, f) == im->width * im->height;
    fclose(f);
    return ok;
}
void image_texture_free(struct texture_image *im) { free(im->pixels); im->pixels = NULL; }
/* argv: W H x y w h out.ppm; prints the boxes red (left), green (right) and white (the word) fill. */
int main(int argc, char **argv)
{
    int W = atoi(argv[1]), H = atoi(argv[2]);
    uint8_t *b = nuubos_bezel_buffer(W, H, atof(argv[3]), atof(argv[4]), atof(argv[5]), atof(argv[6]));
    FILE *f = fopen(argv[7], "wb");
    (void)argc;
    if (!b || !f) return 1;
    fprintf(f, "P6\n%d %d\n255\n", W, H);
    for (int i = 0; i < W * H; i++) fwrite(b + i * 4, 1, 3, f);
    fclose(f);
    for (int k = 0; k < 3; k++) {
        int x0 = W, y0 = H, x1 = -1, y1 = -1;
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
            uint8_t *p = b + (y * W + x) * 4;
            bool r = p[0] > 200, g = p[1] > 200, l = p[2] > 200;
            if (k == 0 ? r && !g && !l : k == 1 ? !r && g && !l : r && g && l) {
                if (x < x0) x0 = x;
                if (y < y0) y0 = y;
                if (x > x1) x1 = x;
                if (y > y1) y1 = y;
            }
        }
        if (x1 < 0) printf("%s -\n", k == 0 ? "left" : k == 1 ? "right" : "word");
        else printf("%s %d %d %d %d\n", k == 0 ? "left" : k == 1 ? "right" : "word", x0, y0, x1, y1);
    }
    return 0;
}
EOC
cc -std=gnu11 -O2 -Wall -Wno-unused-function -I"$T" -I"$HERE/.." -o "$T/t" "$T/t.c" -lm || exit 1
OUT="${1:-$T}" T="$T" HERE="$HERE" REPO="$HERE/../../../.." python3 - <<'E'
import os, re, struct, subprocess, sys, threading
from concurrent.futures import ThreadPoolExecutor
T, OUT = os.environ['T'], os.environ['OUT']
fails = 0
# The word: a flat box here, as wide against its height as the real one.
open(T + '/logo', 'wb').write(b'47 9\n' + struct.pack('<I', 0xffff00ff) * 47 * 9)
def draw(name, theme, W, H, pic):
    open(T + '/theme', 'w').write(theme)
    env = dict(os.environ, NUUBOS_RA_THEME_BEZEL=T + '/theme',
               NUUBOS_RA_BEZEL='0.5 0.5 0.5 0 - %s/logo 0 0 0 1 1 1 1 1 1' % T)
    o = subprocess.run([T + '/t', str(W), str(H)] + [str(v) for v in pic] + ['%s/%s.ppm' % (OUT, name)],
                       env=env, capture_output=True, text=True, check=True).stdout
    return {l.split()[0]: tuple(map(int, l.split()[1:])) if l.split()[1] != '-' else None for l in o.splitlines()}
def check(what, ok, got):
    global fails
    print('[%s] %s%s' % ('PASS' if ok else 'FAIL', what, '' if ok else ' %s' % got))
    fails += not ok
M = 'matte solid 0 0 0\n'
tree = '100-150-ffff0000.box'
two = M + 'decor left 50 %s -\ndecor right 0 logo -\n' % tree
inside = lambda b, x0, y0, x1, y1: b and b[0] >= x0 and b[1] >= y0 and b[2] < x1 and b[3] < y1
g = draw('gba-square', two, 720, 720, (0, 0, 720, 480))
check('GBA on a square screen: the picture and the word are under the game', inside(g['left'], 0, 480, 360, 720) and inside(g['word'], 0, 480, 720, 720), g)
check('... beside each other', g['left'] and g['word'] and g['left'][2] < g['word'][0], g)
g = draw('gba-bottom', two, 720, 720, (0, 240, 720, 480))
check('... and over it with Picture Position at the bottom', inside(g['left'], 0, 0, 360, 240) and inside(g['word'], 0, 0, 720, 240), g)
g = draw('gb-square', two, 720, 720, (0, 0, 720, 648))
check('Game Boy, a thin strip: both', inside(g['left'], 0, 648, 200, 720) and inside(g['word'], 200, 648, 720, 720), g)
g = draw('gba-vga', two, 640, 480, (0, 0, 640, 427))
check('GBA at 640x480: both', inside(g['left'], 0, 427, 200, 480) and inside(g['word'], 200, 427, 640, 480), g)
g = draw('alone', M + 'decor right 0 logo -\n', 720, 720, (0, 0, 720, 480))
check('the word alone: in the middle', inside(g['word'], 0, 480, 720, 720) and abs(g['word'][0] + g['word'][2] - 719) < 8, g)
g = draw('snes-wide', two, 720, 480, (100, 0, 520, 480))
check('room at the sides: they stay there', inside(g['left'], 0, 0, 100, 480) and inside(g['word'], 620, 0, 720, 480), g)
g = draw('own-bottom', M + 'decor left 50 %s -\ndecor bottom 0 60-60-ff00ff00.box -\n' % tree, 720, 720, (0, 0, 720, 480))
check('a theme with its own bottom keeps it', g['left'] is None and inside(g['right'], 0, 480, 720, 720), g)
g = draw('both', M + 'decor left 0 %s -\ndecor right 0 60-60-ff00ff00.box -\n' % tree, 640, 480, (0, 0, 640, 427))
check('two pictures: one at each end', inside(g['left'], 0, 427, 320, 480) and inside(g['right'], 320, 427, 640, 480), g)
g = draw('full', two, 640, 480, (0, 0, 640, 480))
check('a game that fills the screen: nothing', not any(g.values()), g)
# Edges: repeated from side to side, on the room outside the frame; what stands
# has its feet in the ground.
edges = M + 'edge top 40 30-20-ffff0000.box\nedge bottom 50 30-20-ff00ff00.box\n'
g = draw('edge-sides', edges, 1280, 720, (160, 0, 960, 720))
check('edges beside a game: top and bottom of the screen, from side to side', g['left'] == (0, 0, 1279, 59) and g['right'] == (0, 645, 1279, 719), g)
g = draw('edge-under', edges, 720, 720, (0, 0, 720, 480))
check('... under it: both in the band, a third of it at most', g['left'] == (0, 480, 719, 539) and inside(g['right'], 0, 639, 720, 720) and g['right'][3] == 719, g)
g = draw('edge-both', edges, 720, 720, (0, 120, 720, 480))
check('... bands above and below: one in each', inside(g['left'], 0, 0, 720, 120) and inside(g['right'], 0, 600, 720, 720), g)
g = draw('edge-none', edges, 640, 480, (0, 0, 640, 480))
check('... none over a game that fills the screen', not any(g.values()), g)
g = draw('tint', M + 'tint 0 1 0\ndecor left 0 100-150-ffffffff.box -\n', 1280, 720, (160, 0, 960, 720))
check('a tint: a white picture in the colour of the mood', g['right'] and not g['word'], g)
g = draw('stand', M + 'edge bottom 50 30-20-ff00ff00.box\ndecor left 0 %s - stand\n' % tree, 1280, 720, (160, 0, 960, 720))
check('what stands is at the bottom, its feet in the ground', g['left'] and 645 < g['left'][3] < 719, g)
g = draw('narrow', M + 'decor left 0 %s -\n' % tree, 720, 480, (40, 0, 640, 480))
check('a narrow side still has its picture', g['left'] and g['left'][2] - g['left'][0] >= 30, g)
# The systems' own consoles (bezels.conf).
E2 = os.environ['REPO'] + '/package/nuubos/'
lines = [l.strip().split('|') for l in open(E2 + 'nuubos-emulation/src/bezels.conf') if l[0] not in '#\n']
names = [l[0] for l in lines]
known = [l.split('|') for l in open(E2 + 'nuubos-library/src/systems.conf') if l[0] not in '#\n']
no_games = {'3ds'}  # no emulator for it
missing = [l[0] for l in known if (len(l) < 8 or not l[7].strip()) and l[0] not in names and l[0] not in no_games]
check('every system has its console', not missing, missing)
check('no system twice', len(names) == len(set(names)), names)
src = open(os.environ['HERE'] + '/../nuubos_bezel_render.h').read()
bad = [l for l in lines if len(l) != 8 or l[3] not in ('plain', 'ridges', 'wood') or any('"%s"' % p not in src for p in l[4:6])
       or any(c != '-' and not re.fullmatch('#[0-9a-f]{6}', c) for f in (l[1], l[2], *l[6].split(','), *l[7].split(',')) for c in [f])]
check('every line is understood', not bad, bad)
def console(line, W, H, pic, logo='/logo'):
    out = '%s/c%d.ppm' % (T, threading.get_ident())
    env = dict(os.environ, NUUBOS_RA_BEZEL='0 0 0 0 - %s 0 0 0 1 1 1 1 1 1' % (T + logo), NUUBOS_RA_BEZEL_CONSOLE=line)
    env.pop('NUUBOS_RA_THEME_BEZEL', None)
    subprocess.run([T + '/t', str(W), str(H)] + [str(v) for v in pic] + [out], env=env, stdout=subprocess.DEVNULL, check=True)
    d = open(out, 'rb').read()
    return d[len(d) - W * H * 3:]
open(T + '/nologo', 'wb').write(b'1 1\n' + bytes(4))
def worded(l):
    return any(console('|'.join(l[1:]), W, H, p) != console('|'.join(l[1:]), W, H, p, '/nologo') for W, H, p in
               ((720, 720, (0, 0, 720, 480)), (1280, 720, (160, 0, 960, 720)), (720, 720, (0, 120, 720, 480))))
# Joystick and keyboard beside each other, never over each other: between
# them there are columns of plain shell, on an upright screen too.
def gaps(d, W, y0, y1):
    runs, plain = [], 0
    for x in range(W):
        v = [sum(d[(y * W + x) * 3:(y * W + x) * 3 + 3]) for y in range(y0, y1)]
        plain = plain + 1 if max(v) - min(v) < 90 else 0
        if plain == 4: runs.append(x)
    return runs
def crowded(l):
    d = console('|'.join(['#808080', '-', 'plain'] + l[4:7] + ['-']), 480, 640, (0, 0, 480, 360))
    return not any(480 * 0.25 < x < 480 * 0.62 for x in gaps(d, 480, 380, 632))
pool = ThreadPoolExecutor(os.cpu_count())
over = [l[0] for l, bad in zip(lines, pool.map(crowded, lines)) if bad]
check('the hands never touch on an upright screen', not over, over)
said = [l[0] for l, bad in zip(lines, pool.map(worded, lines)) if bad]
check('no word on a console', not said, said)
check('... nor on the plain border', not any(console('', W, H, p) != console('', W, H, p, '/nologo') for W, H, p in
      ((720, 720, (0, 0, 720, 480)), (1280, 720, (160, 0, 960, 720)))), 'the word')
# Drawn on every screen, and not one point of the game touched (black here).
SCREENS = ((640, 480, (0, 0, 640, 427)), (720, 720, (0, 120, 720, 480)), (720, 480, (40, 0, 640, 480)), (1280, 720, (160, 0, 960, 720)),
           (480, 640, (0, 140, 480, 360)), (1024, 768, (112, 84, 800, 600)), (480, 320, (0, 24, 480, 272)), (720, 480, (3, 1, 713, 478)))
def spoilt(job):
    l, (W, H, pic) = job
    d = console('|'.join(l[1:]), W, H, pic)
    x, y, w, h = pic
    return any(any(d[(r * W + x) * 3:(r * W + x + w) * 3]) for r in range(y, y + h)) or not any(d)
jobs = [(l, s) for l in lines for s in SCREENS]
hurt = [(l[0], s[0], s[1]) for (l, s), bad in zip(jobs, pool.map(spoilt, jobs)) if bad]
check('drawn on eight screens, upright and with room on every side too, never on the game', not hurt, hurt)
sys.exit(fails != 0)
E
