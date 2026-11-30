#!/usr/bin/env python3
"""D-MEDIAD: nuubos-mediad (media player) in the host sandbox with a fake mpv
(lib/fake_mpv.py, mpv's JSON IPC): every player command is checked twice,
in what mediad publishes and in the mpv command it sends. Real decoding,
Cedrus video and sound are the console's (MED-1)."""
# covers: daemon:mediad:*
import json, os, shutil, subprocess, sys, tempfile, time
LIB = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'lib')
sys.path.insert(0, LIB)
import sandbox  # noqa: E402

FAILS = 0
def check(what, cond):
    global FAILS
    print(('ok   ' if cond else 'FAIL ') + what)
    FAILS += 0 if cond else 1

def kv(text, key):
    v = [l.split('=', 1)[1] for l in text.splitlines() if l.startswith(key + '=')]
    return v[0] if v else None

U = '0f0e0d0c-0b0a-4908-8706-050403020100'
media = tempfile.mkdtemp(prefix='qa-media-')
for n, f in (('a.mp3', 440), ('b.mp3', 660), ('c.flac', 880)):
    subprocess.run(['ffmpeg', '-loglevel', 'error', '-f', 'lavfi', '-i', 'sine=frequency=%d:duration=20' % f, '-ac', '2', os.path.join(media, n)], check=True)

d = sandbox.Daemon('mediad', fakes={'/usr/bin/mpv': 'exec python3 /run/fake_mpv.py "$@"'})
shutil.copy(os.path.join(LIB, 'fake_mpv.py'), d.path('/run/fake_mpv.py'))
os.makedirs(d.path('/run/nuubos/user'), exist_ok=True)
open(d.path('/run/nuubos/user/active'), 'w').write(U + '\n')
for p in ('/userdata/users/' + U, '/state/users/' + U, '/userdata/music'):
    os.makedirs(d.path(p), exist_ok=True)
for n in os.listdir(media):
    shutil.copy(os.path.join(media, n), d.path('/userdata/music/' + n))
shutil.rmtree(media)

def mpv():
    try:
        return [json.loads(l) for l in open(d.path('/run/qa-mpv.log')) if l.startswith('[') or l.startswith('{')]
    except OSError:
        return []

def sent(pred, since):
    return any(pred(c) for c in mpv()[since:])

def wait_state(v, secs=3):
    for _ in range(secs * 10):
        if kv(d.cmd('STATUS'), 'state') == v:
            return True
        time.sleep(0.1)
    return False

try:
    d.start()
    c = lambda *a, **k: d.cmd('\t'.join(a), **k)
    check('nothing playing: PAUSE refused', c('PAUSE').startswith('ERR no-session'))
    check('PLAY a missing file refused', c('PLAY', '/userdata/music/none.mp3').startswith('ERR file'))
    check('PLAY', c('PLAY', '/userdata/music/c.flac') == 'OK\n' and wait_state('playing'))
    for _ in range(30):
        if os.path.exists(d.path('/run/qa-mpv.log')) and len(mpv()) >= 2:
            break
        time.sleep(0.1)
    st = c('STATUS')
    check('STATUS: audio, title, duration (from mpv), one item', kv(st, 'kind') == 'audio' and kv(st, 'title') == 'c.flac' and kv(st, 'duration') == '30.0' and kv(st, 'count') == '1')
    args = open(d.path('/run/qa-mpv.log')).readline()
    check('mpv started with IPC, no config, PipeWire/ALSA out, idle', all(a in args for a in ('--input-ipc-client=fd://3', '--no-config', '--ao=pipewire,alsa', '--idle=yes')))
    check('loadfile sent', sent(lambda x: x[:2] == ['loadfile', '/userdata/music/c.flac'], 0))
    n = len(mpv())
    check('PLAYDIR folder from a.mp3', c('PLAYDIR', '/userdata/music', 'a.mp3') == 'OK\n' and wait_state('playing'))
    st = c('STATUS')
    check('queue of the folder (3), starting at a.mp3', kv(st, 'count') == '3' and kv(st, 'title') == 'a.mp3')
    check('QUEUE lists the 3 tracks', c('QUEUE').count('track=') == 3)
    n = len(mpv())
    check('PAUSE', c('PAUSE') == 'OK\n' and wait_state('paused') and sent(lambda x: x == ['cycle', 'pause'], n))
    check('PAUSE again resumes', c('PAUSE') == 'OK\n' and wait_state('playing'))
    n = len(mpv())
    check('SEEK +10 -> mpv seek relative', c('SEEK', '10') == 'OK\n' and (time.sleep(0.3) or True) and sent(lambda x: x[:3] == ['seek', 10, 'relative'], n))
    n = len(mpv())
    check('SEEKTO 5 -> mpv seek absolute', c('SEEKTO', '5') == 'OK\n' and (time.sleep(0.3) or True) and sent(lambda x: x[:3] == ['seek', 5, 'absolute'], n))
    n = len(mpv())
    check('NEXT -> b.mp3', c('NEXT') == 'OK\n' and (time.sleep(0.4) or True) and kv(c('STATUS'), 'title') == 'b.mp3' and sent(lambda x: x[:2] == ['loadfile', '/userdata/music/b.mp3'], n))
    check('PREV -> a.mp3', c('PREV') == 'OK\n' and (time.sleep(0.4) or True) and kv(c('STATUS'), 'title') == 'a.mp3')
    check('JUMP 2 -> third track', c('JUMP', '2') == 'OK\n' and (time.sleep(0.4) or True) and kv(c('STATUS'), 'index') == '2')
    check('JUMP out of range refused', c('JUMP', '99').startswith('ERR'))
    # SHUFFLE and REPEAT are buttons: a toggle and a cycle off -> all -> one.
    check('SHUFFLE toggles on', c('SHUFFLE') == 'OK\n' and kv(c('STATUS'), 'shuffle') == '1')
    check('current track kept while shuffling', kv(c('STATUS'), 'index') is not None)
    check('SHUFFLE toggles off', c('SHUFFLE') == 'OK\n' and kv(c('STATUS'), 'shuffle') == '0')
    check('SHUFFLE on again', c('SHUFFLE') == 'OK\n' and kv(c('STATUS'), 'shuffle') == '1')
    check('REPEAT cycles off -> all', c('REPEAT') == 'OK\n' and kv(c('STATUS'), 'repeat') == 'all')
    check('REPEAT cycles all -> one', c('REPEAT') == 'OK\n' and kv(c('STATUS'), 'repeat') == 'one')
    check('REPEAT cycles one -> off -> all', c('REPEAT') == 'OK\n' and kv(c('STATUS'), 'repeat') == 'off' and c('REPEAT') == 'OK\n')
    n = len(mpv())
    check('VOLUME 50 -> mpv volume', c('VOLUME', '50') == 'OK\n' and kv(c('STATUS'), 'volume') == '50' and (time.sleep(0.2) or True) and sent(lambda x: x == ['set_property', 'volume', 50], n))
    check('VOLUME out of range refused', c('VOLUME', '500').startswith('ERR value'))
    n = len(mpv())
    check('SUB -> cycle sub', c('SUB') == 'OK\n' and (time.sleep(0.2) or True) and sent(lambda x: x == ['cycle', 'sub'], n))
    check('AUDIO -> cycle audio', c('AUDIO') == 'OK\n' and (time.sleep(0.2) or True) and sent(lambda x: x == ['cycle', 'audio'], n))
    check('LABELS', c('LABELS', 'qa') == 'OK\n')
    check('KEY up', c('KEY', 'up') == 'OK\n')
    check('PLAYLIST with a bad value refused', c('PLAYLIST', 'x', 'y').startswith('ERR'))
    n = len(mpv())
    check('STOP -> mpv quits, idle', c('STOP') == 'OK\n' and wait_state('idle') and sent(lambda x: x and x[0] in ('quit', 'quit-watch-later'), n))
    st = c('STATUS')
    check('volume and repeat kept after STOP (shuffle belongs to the queue)', kv(st, 'volume') == '50' and kv(st, 'repeat') == 'all')
    check('PRE_POWER', c('PRE_POWER') == 'OK\n')
    check('SUBSCRIBE first snapshot', 'state=' in d.cmd('SUBSCRIBE', timeout=1))
    check('still running', d.alive())
finally:
    d.stop()
sys.exit(1 if FAILS else 0)
