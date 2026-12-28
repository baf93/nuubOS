#!/usr/bin/env python3
"""D-PORTSD: nuubos-portsd (ports, PortMaster) in the host sandbox with a fake
PortMaster downloader: check/install/remove/rollback/cancel and auto update,
location (console / SD2 refused without a card), the 32-bit runtime
(download with progress, cancel, remove; downloaded by itself after a
PortMaster install or check unless the user removed it), per-port media access
(persisted), session commands refused without a session, launches of
missing ports or games refused; the third-party applications of the image
(KOReader's manifest, a fake nuubos-app-get): check, install with cancel and
failure, launch checks (absent, profile, its config folder), remove. Real
port sessions (sandbox, mounts,
pause/resume) are the console's (PORT-1)."""
# covers: daemon:portsd:STATUS daemon:portsd:SUBSCRIBE daemon:portsd:MEDIA_ACCESS daemon:portsd:PM_CHECK daemon:portsd:PM_INSTALL daemon:portsd:PM_CANCEL daemon:portsd:PM_REMOVE daemon:portsd:PM_ROLLBACK daemon:portsd:PM_AUTO_UPDATE daemon:portsd:LOCATION daemon:portsd:REFRESH daemon:portsd:PRE_POWER daemon:portsd:RT_INSTALL daemon:portsd:RT_CANCEL daemon:portsd:RT_REMOVE daemon:portsd:LAUNCH_APP daemon:portsd:LAUNCH_EMULATOR daemon:portsd:APP_CHECK daemon:portsd:APP_INSTALL daemon:portsd:APP_CANCEL daemon:portsd:APP_REMOVE daemon:portsd:GAME_MENU daemon:portsd:MENU_KEY
import os, re, sys, time
sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'lib'))
import sandbox  # noqa: E402

FAILS = 0
def check(what, cond):
    global FAILS
    print(('ok   ' if cond else 'FAIL ') + what)
    FAILS += 0 if cond else 1

def kv(text, key):
    v = [l.split('=', 1)[1] for l in text.splitlines() if l.startswith(key + '=')]
    return v[0] if v else None

# The runtime file name of the image (nuubos-ports.mk), as the real helper writes it.
RUNTIME = re.search(r'^NUUBOS_PORTS_ARMHF_FILE = (\S+)', open(os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(
    os.path.dirname(os.path.abspath(__file__))))), 'package/nuubos/nuubos-ports/nuubos-ports.mk')).read(), re.M).group(1)
GET = '''case "$1" in
check) echo "@latest 2026.06.23" ;;
install) [ -e /run/qa-slow ] && sleep 30; mkdir -p "$2/PortMaster" && echo '#!/bin/sh' > "$2/PortMaster/PortMaster.sh" && echo 2026.06.23 > "$2/PortMaster/version" && echo "@done 2026.06.23" ;;
remove) rm -rf "$2/PortMaster" && echo "@done" ;;
runtime-install) echo "@progress 40"; [ -e /run/qa-slow ] && sleep 30
    mkdir -p "$2/.nuubos" && echo qa > "$2/.nuubos/RUNTIME" && echo "@done RUNTIME" ;;
runtime-remove) rm -f "$2/.nuubos/nuubos-armhf-runtime-"* ;;
esac
exit 0'''.replace('RUNTIME', RUNTIME)
# nuubos-app-get install <repo> <pattern> <folder> <root>
APP_GET = '''case "$1" in
check) echo "@latest v2026.07.1" ;;
install) [ -e /run/qa-slow ] && sleep 30; [ -e /run/qa-fail ] && { echo "@error network"; exit 1; }
    mkdir -p "$5" && echo v2026.07.1 > "$5/.nuubos-version" && echo "@done v2026.07.1" ;;
remove) rm -rf "$2" && echo "@done" ;;
esac
exit 0'''
d = sandbox.Daemon('portsd', fakes={'/usr/lib/nuubos/nuubos-portmaster-get': GET,
                                    '/usr/lib/nuubos/nuubos-app-get': APP_GET,
                                    '/usr/lib/nuubos/apps/koreader.sh': 'sleep 5'})
ports = '/userdata/roms/ports'
os.makedirs(d.path(ports), exist_ok=True)
open(d.path(ports + '/QA Game.sh'), 'w').write('#!/bin/bash\nsleep 5\n')

def wait(key, val, secs=5):
    for _ in range(secs * 10):
        if kv(d.cmd('STATUS'), key) == val:
            return True
        time.sleep(0.1)
    return False

try:
    d.start()
    c = lambda *a, **k: d.cmd('\t'.join(a), **k)
    st = c('STATUS')
    check('STATUS idle, PortMaster absent', kv(st, 'state') == 'idle' and kv(st, 'portmaster') == 'absent')
    check('MEDIA_ACCESS default off', c('MEDIA_ACCESS', 'QA Game.sh') == 'OK 0\n')
    check('MEDIA_ACCESS on', c('MEDIA_ACCESS', 'QA Game.sh', '1') == 'OK\n' and c('MEDIA_ACCESS', 'QA Game.sh') == 'OK 1\n')
    check('media access persisted', 'QA Game.sh' in open(d.path('/state/ports/media-access.conf')).read())
    check('PM_CHECK', c('PM_CHECK') == 'OK\n' and wait('portmaster_job', 'idle'))
    open(d.path('/run/qa-slow'), 'w').close()
    check('PM_INSTALL (slow) starts', c('PM_INSTALL') == 'OK\n' and not wait('portmaster_job', 'idle', 1))
    check('second install while busy refused', c('PM_INSTALL').startswith('ERR busy'))
    check('PM_CANCEL', c('PM_CANCEL') == 'OK\n' and wait('portmaster_job', 'idle') and kv(c('STATUS'), 'portmaster') == 'absent')
    os.unlink(d.path('/run/qa-slow'))
    check('PM_INSTALL', c('PM_INSTALL') == 'OK\n' and wait('portmaster', 'installed'))
    check('version shown', kv(c('STATUS'), 'portmaster_version') == '2026.06.23')
    check('downloader called with the ports folder', any('install ' + ports in l for l in d.fake_calls()))
    # The 32-bit runtime (docs/dev/ports-armhf.md): a PortMaster install
    # downloads it by itself (user decision 2026-12-10).
    rt_calls = lambda: sum('runtime-install ' in l for l in d.fake_calls())
    check('PortMaster install downloads the 32-bit runtime by itself', wait('armhf', 'installed') and rt_calls() == 1)
    check('RT_REMOVE by the user', c('RT_REMOVE') == 'OK\n' and wait('armhf', 'absent')
          and os.path.exists(d.path(ports + '/.nuubos/armhf-declined')))
    check('PM_CHECK after a removal: no automatic download', c('PM_CHECK') == 'OK\n' and wait('portmaster_job', 'idle')
          and not wait('armhf', 'installed', 1) and rt_calls() == 1)
    st = c('STATUS')
    # (armhf_size comes from nuubos-ports.mk: 0 in this host build)
    check('32-bit runtime absent, size field', kv(st, 'armhf') == 'absent' and kv(st, 'armhf_job') == 'idle'
          and (kv(st, 'armhf_size') or '').isdigit())
    open(d.path('/run/qa-slow'), 'w').close()
    check('RT_INSTALL (slow) starts, progress shown', c('RT_INSTALL') == 'OK\n' and wait('armhf_progress', '40'))
    check('PortMaster install while the runtime downloads refused', c('PM_INSTALL').startswith('ERR busy'))
    check('RT_CANCEL', c('RT_CANCEL') == 'OK\n' and wait('armhf_job', 'idle') and kv(c('STATUS'), 'armhf') == 'absent'
          and kv(c('STATUS'), 'armhf_error') == '')
    os.unlink(d.path('/run/qa-slow'))
    check('RT_INSTALL clears the removal mark', not os.path.exists(d.path(ports + '/.nuubos/armhf-declined')))
    check('PM_CHECK with the runtime missing downloads it by itself', c('PM_CHECK') == 'OK\n'
          and wait('armhf', 'installed') and rt_calls() == 3)
    check('RT_INSTALL', c('RT_INSTALL') == 'OK\n' and wait('armhf_job', 'idle') and kv(c('STATUS'), 'armhf') == 'installed')
    check('runtime downloader called with the ports folder', any('runtime-install ' + ports in l for l in d.fake_calls()))
    check('RT_REMOVE', c('RT_REMOVE') == 'OK\n' and wait('armhf', 'absent'))
    check('PM_AUTO_UPDATE 0', c('PM_AUTO_UPDATE', '0') == 'OK\n')
    check('PM_ROLLBACK without a previous version refused', c('PM_ROLLBACK').startswith('ERR unavailable'))
    check('LOCATION console', c('LOCATION', 'console') == 'OK\n')
    check('LOCATION sd2 without a card refused', c('LOCATION', 'sd2').startswith('ERR card'))
    check('LOCATION bad value refused', c('LOCATION', 'moon').startswith('ERR location'))
    check('REFRESH', c('REFRESH') == 'OK\n')
    check('MENU_KEY without a session refused', c('MENU_KEY', '1').startswith('ERR no-session')
          and kv(c('STATUS'), 'menu_key') == '0')
    for cmd in ('PAUSE', 'RESUME', 'QUIT', 'GAME_MENU'):
        check('%s without a session refused' % cmd, c(cmd).startswith('ERR no-session'))
    check('LAUNCH a missing port refused', c('LAUNCH', 'nope.sh').startswith('ERR'))
    check('LAUNCH_GAME unknown game refused', c('LAUNCH_GAME', '0123456789abcdef').startswith('ERR game'))
    # A game of emud's on the screen: no port and no application over it (2026-12-28).
    import socket, threading
    emu = socket.socket(socket.AF_UNIX); emu.bind(d.path('/run/nuubos/emud.sock')); emu.listen(4)
    said = ['running']
    def answer():
        while True:
            try:
                k, _ = emu.accept()
            except OSError:
                return
            k.recv(64); k.sendall(('state=%s\ngame=x\n' % said[0]).encode()); k.close()
    threading.Thread(target=answer, daemon=True).start()
    check('LAUNCH while a game runs refused', c('LAUNCH', 'QA Game.sh') == 'ERR busy\n')
    check('LAUNCH_APP while a game runs refused', c('LAUNCH_APP', 'ok') == 'ERR busy\n')
    said[0] = 'idle'
    check('no game: asked again, not busy', not c('LAUNCH', 'nope.sh').startswith('ERR busy'))
    emu.close(); os.unlink(d.path('/run/nuubos/emud.sock'))
    # External applications (docs/dev/external-apps.md): every refusal of
    # LAUNCH_APP; the real launch in the sandbox is the console's.
    apps, approot = '/userdata/applications', '/userdata/apps'
    os.makedirs(d.path(apps), exist_ok=True)
    os.makedirs(d.path(approot + '/qa/bin'), exist_ok=True)
    open(d.path(approot + '/qa/bin/run.sh'), 'w').write('#!/bin/sh\nsleep 5\n')
    def manifest(name, body):
        open(d.path(apps + '/' + name + '.app'), 'w').write(body)
    manifest('qa', 'ID=qa\nNAME=QA\nEXEC=bin/run.sh\nACCESS=roms saves\n')
    manifest('builtin', 'ID=builtin\nNAME=Built-in\n')
    manifest('abs', 'ID=abs\nEXEC=/bin/sh\n')
    manifest('up', 'ID=up\nEXEC=../qa/bin/run.sh\n')
    manifest('nofile', 'ID=nofile\nEXEC=run.sh\n')
    manifest('acc', 'ID=acc\nEXEC=bin/run.sh\nACCESS=roms network\n')
    os.makedirs(d.path(approot + '/acc/bin'), exist_ok=True)
    open(d.path(approot + '/acc/bin/run.sh'), 'w').write('#!/bin/sh\n')
    # (the host has no cgroup: a valid manifest gets as far as ERR sandbox)
    os.makedirs(d.path(approot + '/ok'), exist_ok=True)
    open(d.path(approot + '/ok/run.sh'), 'w').write('#!/bin/sh\n')
    manifest('ok', 'ID=ok\nEXEC=run.sh\nACCESS=roms,media\n')
    check('LAUNCH_APP valid manifest passes the checks', c('LAUNCH_APP', 'ok') == 'ERR sandbox\n')
    for aid, err, what in (('nope', 'app', 'unknown id'), ('builtin', 'app', 'manifest without EXEC'),
                           ('Bad/Id', 'app', 'id with bad characters'), ('abs', 'exec', 'absolute EXEC'),
                           ('up', 'exec', 'EXEC out of its folder'), ('nofile', 'exec', 'missing EXEC file'),
                           ('acc', 'access', 'unknown ACCESS word'), ('qa', 'user', 'saves without an active user')):
        r = c('LAUNCH_APP', aid)
        check('LAUNCH_APP %s refused (%s): %s' % (what, err, r.strip()), r == 'ERR %s\n' % err)
    # User emulators (docs/dev/emulation.md): LAUNCH_EMULATOR from emud,
    # every refusal; the real launch is the console's.
    emus, user = '/userdata/emulators', '0123abcd-0000-4000-8000-00000000aaaa'
    os.makedirs(d.path(emus + '/qemu/bin'), exist_ok=True)
    open(d.path(emus + '/qemu/bin/run.sh'), 'w').write('#!/bin/sh\nsleep 5\n')
    open(d.path(emus + '/qemu/emulator.conf'), 'w').write('NAME=QA Emu\nSYSTEMS=psx, n64\nEXEC=bin/run.sh\n')
    os.makedirs(d.path(emus + '/bad'), exist_ok=True)
    open(d.path(emus + '/bad/emulator.conf'), 'w').write('NAME=Bad\nSYSTEMS=psx\nEXEC=../qemu/bin/run.sh\n')
    os.makedirs(d.path('/userdata/roms/psx'), exist_ok=True)
    open(d.path('/userdata/roms/psx/Game.cue'), 'w').write('qa')
    base = '/userdata/users/' + user
    for sub in ('/saves/psx', '/states/psx'):
        os.makedirs(d.path(base + sub), exist_ok=True)
    game, gid = '/userdata/roms/psx/Game.cue', '0123456789abcdef'
    emu = lambda eid='qemu', g=gid, system='psx', content=game, saves=base + '/saves/psx', states=base + '/states/psx': \
        c('LAUNCH_EMULATOR', eid, g, system, content, saves, states)
    check('LAUNCH_EMULATOR without an active user refused', emu() == 'ERR user\n')
    os.makedirs(d.path('/run/nuubos/user'), exist_ok=True)
    open(d.path('/run/nuubos/user/active'), 'w').write(user + '\n')
    r = emu()
    check('LAUNCH_EMULATOR valid request passes the checks: ' + r.strip(), r == 'ERR sandbox\n')
    check('LAUNCH_EMULATOR made the profile config folder', os.path.isdir(d.path(base + '/appdata/user_qemu')))
    for args, err, what in (({'eid': 'nope'}, 'emulator', 'unknown emulator'),
                            ({'eid': 'Bad/Id'}, 'emulator', 'id with bad characters'),
                            ({'eid': 'bad'}, 'exec', 'EXEC out of its folder'),
                            ({'system': 'gba'}, 'system', 'system not in SYSTEMS'),
                            ({'g': 'xyz'}, 'game', 'bad game id'),
                            ({'content': '/etc/passwd'}, 'game', 'game outside USERDATA'),
                            ({'content': '/userdata/roms/psx/None.cue'}, 'game', 'missing game file'),
                            ({'saves': '/userdata'}, 'storage', 'saves outside the profile'),
                            ({'states': '/userdata/users/' + user + '/../../roms'}, 'storage', 'states escaping the profile')):
        r = emu(**args)
        check('LAUNCH_EMULATOR %s refused (%s): %s' % (what, err, r.strip()), r == 'ERR %s\n' % err)
    check('LAUNCH_EMULATOR with too few fields unknown', not c('LAUNCH_EMULATOR', 'qemu', gid).startswith('OK'))
    # Third-party applications of the image (GET=, KOReader's manifest of
    # the built image): the active user above is set.
    def app_get(aid='koreader'):
        v = [l.split('=', 1)[1].split('\t') for l in c('STATUS').splitlines() if l.startswith('app_get=' + aid + '\t')]
        return v[0] if v else None
    def app_wait(field, val, secs=5):
        for _ in range(secs * 10):
            g = app_get()
            if g and g[field] == val:
                return True
            time.sleep(0.1)
        return False
    g = app_get()
    check('image manifest koreader.app (build nuubos-ports): snapshot line %s' % g,
          g is not None and g[1:4] == ['', '', 'idle'])
    if g:
        check('APP_CHECK unknown id refused', c('APP_CHECK', 'nope') == 'ERR app\n')
        check('LAUNCH_APP before the download: ERR absent', c('LAUNCH_APP', 'koreader') == 'ERR absent\n')
        check('APP_CHECK: latest release', c('APP_CHECK', 'koreader') == 'OK\n' and app_wait(2, 'v2026.07.1'))
        open(d.path('/run/qa-slow'), 'w').close()
        check('APP_INSTALL (slow) starts', c('APP_INSTALL', 'koreader') == 'OK\n' and app_wait(3, 'installing'))
        check('second app job refused while busy', c('APP_CHECK', 'koreader') == 'ERR busy\n')
        check('APP_CANCEL: nothing installed, no error', c('APP_CANCEL', 'koreader') == 'OK\n' and app_wait(3, 'idle')
              and app_get()[1] == '' and app_get()[5] == '')
        os.unlink(d.path('/run/qa-slow'))
        open(d.path('/run/qa-fail'), 'w').close()
        check('APP_INSTALL failure: error network', c('APP_INSTALL', 'koreader') == 'OK\n' and app_wait(5, 'network'))
        os.unlink(d.path('/run/qa-fail'))
        check('APP_INSTALL: installed version, error cleared', c('APP_INSTALL', 'koreader') == 'OK\n'
              and app_wait(1, 'v2026.07.1') and app_get()[5] == '')
        check('helper called with the archive folder and the app folder',
              any('install koreader/koreader koreader-linux-arm64-*.tar.xz lib/koreader /userdata/apps/koreader' in l
                  for l in d.fake_calls()))
        check('books folder made at the install', os.path.isdir(d.path('/userdata/books')))
        r = c('LAUNCH_APP', 'koreader')
        check('LAUNCH_APP of the image launcher passes the checks: ' + r.strip(), r == 'ERR sandbox\n')
        check('LAUNCH_APP made the profile config folder', os.path.isdir(d.path(base + '/appdata/koreader')))
        check('APP_REMOVE', c('APP_REMOVE', 'koreader') == 'OK\n' and app_wait(1, '')
              and not os.path.exists(d.path('/userdata/apps/koreader')))
    check('PRE_POWER sleep', c('PRE_POWER', 'sleep') == 'OK\n')
    d.restart()
    check('after restart: PortMaster installed, media access kept', kv(d.cmd('STATUS'), 'portmaster') == 'installed' and d.cmd('MEDIA_ACCESS\tQA Game.sh') == 'OK 1\n')
    check('PM_REMOVE', d.cmd('PM_REMOVE') == 'OK\n' and wait('portmaster', 'absent'))
    check('SUBSCRIBE first snapshot', 'state=' in d.cmd('SUBSCRIBE', timeout=1))
    check('still running', d.alive())
finally:
    d.stop()

# Nightly 2: the image carries the runtime (package nuubos-armhf-runtime).
d = sandbox.Daemon('portsd', fakes={'/usr/lib/nuubos/nuubos-portmaster-get': GET,
                                    '/usr/lib/nuubos/armhf/' + RUNTIME: 'qa'})
try:
    os.makedirs(d.path(ports + '/PortMaster'), exist_ok=True)
    open(d.path(ports + '/PortMaster/version'), 'w').write('2026.06.23\n')
    open(d.path(ports + '/PortMaster/PortMaster.sh'), 'w').write('#!/bin/sh\n')
    os.makedirs(d.path(ports + '/.nuubos'), exist_ok=True)
    open(d.path(ports + '/.nuubos/' + RUNTIME), 'w').write('qa')
    d.start()
    c = lambda *a, **k: d.cmd('\t'.join(a), **k)
    st = c('STATUS')
    check('runtime in the image: installed, builtin', kv(st, 'armhf') == 'installed' and kv(st, 'armhf_builtin') == '1')
    check('runtime in the image: RT_REMOVE/RT_INSTALL refused', c('RT_REMOVE') == 'ERR builtin\n'
          and c('RT_INSTALL') == 'ERR builtin\n')
    check('runtime in the image: the downloaded copy goes at the next check, nothing downloaded',
          c('PM_CHECK') == 'OK\n' and wait('portmaster_job', 'idle')
          and not os.path.exists(d.path(ports + '/.nuubos/' + RUNTIME))
          and not any('runtime-install' in l for l in d.fake_calls()))
finally:
    d.stop()
sys.exit(1 if FAILS else 0)
