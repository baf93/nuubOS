#!/usr/bin/env python3
# Host test: the games' sheets in one file per system (meta-store.h): what is
# written is read, also after a cut write, by two programs at once, with the
# older one-file-per-game folder and with one shared by Syncthing.
# Run: python3 package/nuubos/nuubos-library/tests/meta-store.py
import os, shutil, subprocess, sys, tempfile

here = os.path.dirname(os.path.abspath(__file__))
t = tempfile.mkdtemp()
root = t + '/m'
d = root + '/snes'
pack = d + '/games.pack'
open(t + '/x.c', 'w').write(r"""
#include "meta-store.h"
int main(int c, char **v)
{
	static char buf[META_SHEET_MAX + 2];
	size_t n;
	if (!strcmp(v[1], "get")) {
		char *s = meta_load(v[2], "snes", v[3], &n);
		if (!s) return 3;
		fwrite(s, 1, n, stdout); free(s); return 0;
	}
	if (!strcmp(v[1], "put")) { n = fread(buf, 1, sizeof(buf), stdin); return !meta_store(v[2], "snes", v[3], buf, n); }
	if (!strcmp(v[1], "del")) return !meta_store(v[2], "snes", v[3], NULL, 0);
	if (!strcmp(v[1], "many")) {
		for (int i = 0; i < atoi(v[4]); i++) {
			char k[64];
			int l = snprintf(buf, sizeof(buf), "title=%s %d\n", v[3], i);
			snprintf(k, sizeof(k), "%s %d", v[3], i);
			if (!meta_store(v[2], "snes", k, buf, (size_t)l)) return 1;
		}
		return 0;
	}
	printf("%d\n", meta_fold(v[2], !strcmp(v[1], "fold")));
	return c < 3;
}
""")
subprocess.check_call(['gcc', '-std=c11', '-D_GNU_SOURCE', '-g', '-fsanitize=address,undefined', '-Wall', '-Wextra', '-Werror',
                       '-Wno-format-truncation', '-I' + here + '/../src', t + '/x.c', '-o', t + '/x'])
fails = 0
def check(name, cond):
    global fails
    if not cond:
        print('[FAIL]', name); fails += 1
def x(*a, data=b''):
    r = subprocess.run([t + '/x', a[0], root] + list(a[1:]), input=data, capture_output=True)
    if r.stderr:
        check('no memory error: ' + r.stderr.decode()[:400], False)
    return r
def get(k):
    r = x('get', k)
    return r.stdout if r.returncode == 0 else None
def fresh():
    shutil.rmtree(root, ignore_errors=True); os.makedirs(d)

fresh()
check('no pack: no sheet', get('A') is None)
check('stored', x('put', 'Zelda (USA)', data=b'title=Zelda\n').returncode == 0 and get('Zelda (USA)') == b'title=Zelda\n')
x('put', 'Mario', data='description=Été\nx=1\n'.encode()); x('put', 'Empty', data=b'')
check('read back, any bytes', get('Mario') == 'description=Été\nx=1\n'.encode() and get('Empty') == b'')
x('put', 'Mario', data=b'title=2\n')
check('the last one counts', get('Mario') == b'title=2\n' and get('Zelda (USA)') == b'title=Zelda\n')
check('one name in any case, like the card', get('MARIO') == b'title=2\n')
check('names that begin alike are different', get('Mari') is None and get('Mario ') is None)
x('del', 'Mario')
check('removed', get('Mario') is None and get('Zelda (USA)') == b'title=Zelda\n')
check('removing what is not there', x('del', 'Nobody').returncode == 0)
check('text that looks like a record', x('put', 'Trick', data=b'\n=5 Zelda (USA)\nwrong\n').returncode == 0
      and get('Zelda (USA)') == b'title=Zelda\n')
check('a name with a line break is refused', x('put', 'a\nb', data=b'x').returncode == 1)
check('too large is refused', x('put', 'Big', data=b'x' * (256 * 1024 + 1)).returncode == 1 and get('Big') is None)

# A power cut at any byte of the last record: the ones before stay, and the
# next write goes on from there.
fresh()
x('put', 'One', data=b'title=One\n'); whole = os.path.getsize(pack)
x('put', 'Two', data=b'title=Two\nyear=1990\n'); full = open(pack, 'rb').read()
ok = True
for cut in range(whole, len(full)):
    open(pack, 'wb').write(full[:cut])
    ok = ok and get('One') == b'title=One\n' and get('Two') is None
check('cut at any byte: the sheets before it stay', ok)
open(pack, 'wb').write(full[:whole] + b'\0' * 40)
check('zeros at the end (exFAT after a cut)', get('One') == b'title=One\n')
x('put', 'Three', data=b'title=Three\n')
check('writing goes on after a cut', get('One') == b'title=One\n' and get('Three') == b'title=Three\n' and b'\0' not in open(pack, 'rb').read())

# It does not grow for ever.
fresh()
x('put', 'Keep', data=b'title=Keep\n')
for i in range(40):
    x('put', 'Same', data=b'y' * 8000)
check('old records are dropped', os.path.getsize(pack) < 90000 and get('Keep') == b'title=Keep\n' and get('Same') == b'y' * 8000)

# Two programs writing at once.
fresh()
ps = [subprocess.Popen([t + '/x', 'many', root, n, '150']) for n in 'abcd']
check('four writers at once lose nothing', [p.wait() for p in ps] == [0] * 4
      and all(get('%s %d' % (n, i)) == b'title=%s %d\n' % (n.encode(), i) for n in 'abcd' for i in (0, 74, 149)))

# The older kind: one file per game.
fresh()
for k in ('Mario', 'Zelda', 'Other'):
    open(d + '/' + k + '.txt', 'w').write('title=file %s\n' % k)
for k in ('Mario.name', 'Mario.tried', 'Zelda.rejected'):
    open(d + '/' + k, 'w').write('keep')
check('a file is read', get('Mario') == b'title=file Mario\n')
x('put', 'Mario', data=b'title=pack\n')
check('stored: the file is replaced by the record', get('Mario') == b'title=pack\n' and not os.path.exists(d + '/Mario.txt'))
open(d + '/Mario.txt', 'w').write('title=restored\n')
check('a file put there later wins', get('Mario') == b'title=restored\n')
check('fold: all of them', x('fold').stdout == b'3\n' and sorted(os.listdir(d)) == ['Mario.name', 'Mario.tried', 'Zelda.rejected', 'games.pack'])
check('fold loses nothing', [get(k) for k in ('Mario', 'Zelda', 'Other')] == [b'title=restored\n', b'title=file Zelda\n', b'title=file Other\n'])
check('fold again: nothing to do', x('fold').stdout == b'0\n' and get('Zelda') == b'title=file Zelda\n')

# A pack that is there and cannot be read (a card error, no permission): nobody
# writes it, its sheets come back with it.
if os.getuid():
    before = open(pack, 'rb').read(); os.chmod(pack, 0)
    open(d + '/Late.txt', 'w').write('title=late\n')
    check('unreadable: nothing stored over it', x('put', 'Zelda', data=b'x').returncode == 1)
    check('unreadable: not folded', x('fold').stdout == b'-1\n' and os.path.exists(d + '/Late.txt'))
    os.chmod(pack, 0o644); os.remove(d + '/Late.txt')
    check('unreadable: still whole', open(pack, 'rb').read() == before)

# Shared by Syncthing: one file per game, no pack.
os.mkdir(root + '/.stfolder')
x('put', 'New', data=b'title=new\n')
check('shared: a file', os.path.exists(d + '/New.txt') and get('New') == b'title=new\n')
check('shared: unpacked', x('unfold').stdout == b'3\n' and not os.path.exists(pack)
      and open(d + '/Zelda.txt').read() == 'title=file Zelda\n' and get('Mario') == b'title=restored\n')
check('shared: never folded', x('fold').stdout == b'0\n' and os.path.exists(d + '/Zelda.txt'))
x('del', 'Zelda')
check('shared: removed', get('Zelda') is None and not os.path.exists(d + '/Zelda.txt'))
check('no partial files', not [f for f in os.listdir(d) if f.endswith('.tmp')])
shutil.rmtree(t)
print('[FAIL] meta-store' if fails else '[PASS] meta-store')
sys.exit(1 if fails else 0)
