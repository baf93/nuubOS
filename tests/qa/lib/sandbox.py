#!/usr/bin/env python3
"""Run a nuubOS C daemon on the host, unmodified, in a bubblewrap sandbox
laid out like the console (docs/dev/qa.md "Daemon sandbox").

  /run, /state, /userdata, /media, /tmp  = folders of a temporary root
  /usr/share/nuubos, /etc/nuubos        = the image's (output/h700/target), read-only
  host /usr, /etc for libraries; no network, own user/pid/ipc namespaces,
  dies with the test. Nothing reaches the host's systemd, D-Bus or files.

  from sandbox import Daemon
  d = Daemon('usersd'); d.start(); d.cmd('STATUS'); d.stop()
"""
import glob, os, re, shutil, socket, subprocess, tempfile, time

QA = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REPO = os.path.dirname(os.path.dirname(QA))
TARGET = os.path.join(REPO, 'output/h700/target')
CACHE = os.path.join(REPO, '.cache/nuubos/qa-daemons')
# QA_SANITIZE=1: the daemons with AddressSanitizer and UndefinedBehaviorSanitizer;
# what they find is in QA_SANITIZE_LOG (default .cache/nuubos/sanitize), a file per process.
SANITIZE = os.environ.get('QA_SANITIZE') == '1'
if SANITIZE:
    CACHE += '-san'

LIBS = {  # include -> pkg-config name / linker flags
    'dbus/dbus.h': 'dbus-1', 'curl/curl.h': 'libcurl', 'pipewire/pipewire.h': 'libpipewire-0.3',
    'alsa/asoundlib.h': 'alsa',
}


def source(name):
    for f in glob.glob(os.path.join(REPO, 'package/nuubos/*/src/%s.c' % name)):
        return f
    raise FileNotFoundError(name)


def build(name):
    """Host binary of the daemon (cached by source mtime). Returns (exe, error)."""
    src = source(name)
    os.makedirs(CACHE, exist_ok=True)
    exe = os.path.join(CACHE, name)
    deps = [src] + glob.glob(os.path.join(os.path.dirname(src), '*.h'))
    if os.path.exists(exe) and all(os.path.getmtime(exe) >= os.path.getmtime(d) for d in deps):
        return exe, None
    text = open(src, encoding='utf-8', errors='replace').read()
    flags = []
    for inc, pc in LIBS.items():
        if '<%s>' % inc in text:
            out = subprocess.run(['pkg-config', '--cflags', '--libs', pc], capture_output=True, text=True)
            flags += out.stdout.split()
    inc = ['-I' + d for d in {os.path.dirname(os.path.dirname(h)) for h in glob.glob(os.path.join(REPO, 'package/nuubos/*/src/nuubos/*.h'))}]
    inc += ['-I' + os.path.join(REPO, 'package/nuubos/nuubos-notify/src/include')]
    # <nuubos/notify.h>: the notify client header lives in nuubos-notify/src.
    shim = os.path.join(CACHE, 'inc/nuubos')
    os.makedirs(shim, exist_ok=True)
    for h in glob.glob(os.path.join(REPO, 'package/nuubos/nuubos-notify/src/*.h')):
        shutil.copy(h, shim)
    # Sources and libraries as in the package .mk (the line building this daemon).
    srcs, libs = [src], []
    for mk in glob.glob(os.path.join(os.path.dirname(os.path.dirname(src)), '*.mk')):
        mt = open(mk).read().replace('\\\n', ' ')
        for line in mt.splitlines():
            if '$(@D)/%s.c' % name in line:
                srcs = [os.path.join(os.path.dirname(src), f) for f in re.findall(r'\$\(@D\)/([\w.-]+\.c)\b', line)]
                libs = re.findall(r'(?<!\S)(-l[\w+.-]+)', line)
                break
    cmd = ['gcc', '-std=gnu11', '-O1', '-D_GNU_SOURCE', '-w', '-I' + os.path.dirname(shim), '-I' + os.path.dirname(src),
           # Headers the package's .mk copies from another package.
           '-iquote', os.path.join(REPO, 'package/nuubos/nuubos-status/src')] + \
          (['-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer'] if SANITIZE else []) + \
          srcs + ['-o', exe, '-lm', '-lpthread'] + libs + flags
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode:
        return None, (r.stderr.strip().splitlines() or ['gcc failed'])[-1][:300]
    return exe, None


class Daemon:
    def __init__(self, name, sock=None, fakes=None):
        """fakes: {console path: shell script} put in the sandbox (calls are
        logged to /run/qa-fakes.log, readable with fake_calls())."""
        self.fakes = fakes or {}
        self.name = name
        self.sockname = sock or name
        self.tmp = tempfile.mkdtemp(prefix='qa-%s-' % name)
        self.root = self.tmp + '/root'
        for d in ('run/nuubos', 'state/config', 'userdata', 'media', 'tmp', 'var'):
            os.makedirs(os.path.join(self.root, d), exist_ok=True)
        self.proc = None

    def path(self, p):  # console path -> host path in the sandbox
        return os.path.join(self.root, p.lstrip('/'))

    def start(self, wait=3.0):
        exe, err = build(self.name)
        if err:
            raise RuntimeError('build: ' + err)
        share = os.path.join(TARGET, 'usr/share/nuubos')
        etc = os.path.join(TARGET, 'etc/nuubos')
        def spread(base, skip):  # an empty base with every host entry bound but skip
            out = ['--tmpfs', base]
            for e in sorted(os.listdir(base)):
                if e in skip:
                    continue
                p = os.path.join(base, e)
                if os.path.islink(p):
                    out += ['--symlink', os.readlink(p), p]
                elif os.path.isdir(p):
                    out += ['--ro-bind', p, p]
                elif os.path.isfile(p):
                    out += ['--ro-bind', p, p]
            return out
        argv = ['bwrap', '--unshare-all', '--die-with-parent', '--new-session', '--uid', '0', '--gid', '0', '--cap-add', 'CAP_SYS_ADMIN', '--cap-add', 'CAP_CHOWN', '--cap-add', 'CAP_FOWNER', '--cap-add', 'CAP_DAC_OVERRIDE']
        # /usr: every folder on the way to a mount of ours (the image's
        # /usr/share/nuubos, fakes under /usr) is spread entry by entry, so
        # the mount point can be created; everything else is bound whole.
        # Fakes are bound file by file on top of the real folder.
        targets = {'/usr/share/nuubos'} | {p for p in self.fakes if p.startswith('/usr/')}
        def tree(base):
            kids = {t[len(base) + 1:].split('/')[0] for t in targets if t.startswith(base + '/')}
            if len(os.listdir(base)) > 200:  # too many for bwrap's 9000 arguments
                return ['--overlay-src', base, '--tmp-overlay', base]
            out = spread(base, kids)
            for k in sorted(kids):
                child = base + '/' + k
                if child not in targets and os.path.isdir(child) and not os.path.islink(child):
                    out += tree(child)
            return out
        argv += tree('/usr')
        argv += ['--symlink', 'usr/lib', '/lib', '--symlink', 'usr/lib', '/lib64',
                 '--symlink', 'usr/bin', '/bin', '--symlink', 'usr/bin', '/sbin']
        # /etc: a writable copy (daemons replace localtime, timezone, ...
        # as on the console); unreadable host files are skipped.
        etc_copy = self.path('etc')
        if not os.path.isdir(etc_copy):
            def ign(d, names):
                return [n for n in names if not os.access(os.path.join(d, n), os.R_OK) and not os.path.islink(os.path.join(d, n))]
            shutil.copytree('/etc', etc_copy, symlinks=True, ignore=ign, ignore_dangling_symlinks=True,
                            copy_function=lambda a, b: shutil.copy2(a, b) if os.access(a, os.R_OK) else None,
                            dirs_exist_ok=True)
            os.makedirs(os.path.join(etc_copy, 'nuubos'), exist_ok=True)
        argv += ['--bind', etc_copy, '/etc']
        argv += ['--proc', '/proc', '--dev', '/dev', '--dir', '/dev/input',
                 '--bind', self.path('run'), '/run', '--bind', self.path('state'), '/state',
                 '--bind', self.path('userdata'), '/userdata', '--bind', self.path('media'), '/media',
                 '--bind', self.path('tmp'), '/tmp', '--bind', self.path('var'), '/var']
        if os.path.isdir(share):
            argv += ['--ro-bind', share, '/usr/share/nuubos']
        if os.path.isdir(etc):
            argv += ['--ro-bind', etc, '/etc/nuubos']
        for i, (p, body) in enumerate(sorted(self.fakes.items())):
            text = '#!/bin/sh\necho "$0 $*" >> /run/qa-fakes.log\n' + body + '\n'
            if p.startswith('/etc/'):  # straight into the writable /etc copy
                f = os.path.join(etc_copy, p[5:])
                os.makedirs(os.path.dirname(f), exist_ok=True)
            else:
                f = self.path('fakes/%d' % i)
                os.makedirs(os.path.dirname(f), exist_ok=True)
                argv += ['--ro-bind', f, p]
            open(f, 'w').write(text)
            os.chmod(f, 0o755)
        self.bin = self.path('qa-bin')
        os.makedirs(self.bin, exist_ok=True)
        if os.path.exists(self.bin + '/qa-daemon'):  # a restart: the old one may still be ending
            os.unlink(self.bin + '/qa-daemon')
        shutil.copy(exe, self.bin + '/qa-daemon')
        argv += ['--ro-bind', self.bin, '/qa']
        if SANITIZE:
            log = os.environ.get('QA_SANITIZE_LOG') or os.path.join(REPO, '.cache/nuubos/sanitize')
            os.makedirs(log, exist_ok=True)
            argv += ['--bind', log, '/sanitize',
                     '--setenv', 'ASAN_OPTIONS', 'detect_leaks=0:log_path=/sanitize/%s.asan' % self.name,
                     '--setenv', 'UBSAN_OPTIONS', 'print_stacktrace=1:log_path=/sanitize/%s.ubsan' % self.name]
        argv += ['/qa/qa-daemon']
        # A private system bus (its own dbus-daemon, outside the sandbox) for
        # daemons that use D-Bus.
        self.bus = None
        if '<dbus/dbus.h>' in open(source(self.name), encoding='utf-8', errors='replace').read():
            os.makedirs(self.path('run/dbus'), exist_ok=True)
            self.bus = subprocess.Popen(['dbus-daemon', '--session', '--nofork',
                                         '--address=unix:path=' + self.path('run/dbus/system_bus_socket')],
                                        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            for _ in range(40):
                if os.path.exists(self.path('run/dbus/system_bus_socket')):
                    break
                time.sleep(0.05)
        self.log = open(self.tmp + '/daemon.log', 'w')
        self.proc = subprocess.Popen(argv, stdin=subprocess.DEVNULL, stdout=self.log, stderr=subprocess.STDOUT)
        sp = self.sock_path()
        t = time.time() + wait
        while time.time() < t:
            if os.path.exists(sp):
                return self
            if self.proc.poll() is not None:
                break
            time.sleep(0.05)
        raise RuntimeError('no socket %s (exit %s): %s' % (sp, self.proc.poll(), self.logtail()))

    def sock_path(self):
        return self.path('run/nuubos/%s.sock' % self.sockname)

    def alive(self):
        return self.proc is not None and self.proc.poll() is None

    def cmd(self, line, timeout=3.0):
        s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        s.settimeout(timeout)
        s.connect(self.sock_path())
        s.sendall(line.encode() + b'\n')
        s.shutdown(socket.SHUT_WR)
        out = b''
        try:
            while True:
                b = s.recv(65536)
                if not b:
                    break
                out += b
        except socket.timeout:
            out += b'<timeout>'
        s.close()
        return out.decode(errors='replace')

    def fake_calls(self):
        try:
            return open(self.path('run/qa-fakes.log')).read().splitlines()
        except OSError:
            return []

    def logtail(self, n=5):
        try:
            return ' | '.join(open(self.tmp + '/daemon.log').read().strip().splitlines()[-n:])
        except OSError:
            return ''

    def restart(self, wait=3.0):
        """New process, same folders (persistence tests)."""
        if getattr(self, 'bus', None):
            self.bus.terminate()
        if self.proc and self.proc.poll() is None:
            self.proc.terminate()
            self.proc.wait(3)
        try:
            os.unlink(self.sock_path())
        except OSError:
            pass
        return self.start(wait)

    def stop(self):
        if getattr(self, 'bus', None):
            self.bus.terminate()
        if self.proc and self.proc.poll() is None:
            self.proc.terminate()
            try:
                self.proc.wait(2)
            except subprocess.TimeoutExpired:
                self.proc.kill()
        shutil.rmtree(self.tmp, ignore_errors=True)
