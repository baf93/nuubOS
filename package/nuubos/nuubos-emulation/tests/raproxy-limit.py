#!/usr/bin/env python3
# Host test of the offline achievements proxy as nuubOS builds it (patch 0002):
# its pictures stay below the limit, the oldest go first, none is fetched on a
# nearly full partition, and a write cut by a full one leaves nothing behind.
import glob, os, sys, tempfile, types
from pathlib import Path

here = os.path.dirname(os.path.abspath(__file__))
found = glob.glob(here + '/../../../../output/*/target/usr/lib/python3*/site-packages/raofflineproxy')
if not found:
    print('[SKIP] raproxy-limit: not built'); sys.exit(0)
t = tempfile.mkdtemp()
os.environ['RAOFFLINEPROXY_CONFIG_DIR'] = t
sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(found[0]))
from raofflineproxy import image_cache as ic, storage

fails = 0
def check(name, cond):
    global fails
    if not cond:
        print('[FAIL]', name); fails += 1

ic._fetch_image = lambda url, agent: b'x' * 4096
ic.CACHE_LIMIT_BYTES = 40 * 4096
room = ic._room_for_images
ic._room_for_images = lambda: True
for i in range(100):
    ic.download_static_image('u', '/Badge/%d.png' % i, 'a')
    p = ic.resolve_cached_static_asset('/Badge/%d.png' % i)
    check('picture %d kept' % i, p is not None)
    if p:
        os.utime(p, (i, i))
left = [int(f.stem) for f in Path(t).rglob('*.png')]
check('below the limit (%d)' % len(left), 25 <= len(left) <= 41)
check('the oldest went', min(left) == 100 - len(left))
ic._room_for_images = lambda: False
ic.download_static_image('u', '/Badge/900.png', 'a')
check('none on a nearly full partition', ic.resolve_cached_static_asset('/Badge/900.png') is None)
os.statvfs = lambda p: types.SimpleNamespace(f_bavail=1000, f_frsize=1024)
check('1 MB free is nearly full', not room())

s = storage.Storage.__new__(storage.Storage)
s._json_path = Path(t) / 'proxy.json'
s._json_path.write_text('{"old": 1}')
s._json_state = {'a': 1}
def full(fd):
    raise OSError(28, 'No space left on device')
keep, os.fsync = os.fsync, full
try:
    s._write_json_state_unlocked()
    check('a full disk is told', False)
except OSError:
    pass
os.fsync = keep
check('the cut copy goes, the old file stays',
      not list(Path(t).glob('proxy.json.tmp*')) and s._json_path.read_text() == '{"old": 1}')
s._write_json_state_unlocked()
check('then it is written', s._json_path.read_text() == '{"a":1}\n')
print('raproxy-limit: %s' % ('FAIL' if fails else 'PASS'))
sys.exit(1 if fails else 0)
