#!/usr/bin/env python3
# Host test: audiod, displayctl, usersd and power.sh all write nuubos.conf
# again whole. At the same time none may lose another's change, and the file is
# never seen cut. Run: python3 package/nuubos/nuubos-displayd/tests/config-writers.py
import os, re, shutil, subprocess, sys, tempfile, threading

here = os.path.dirname(os.path.abspath(__file__))
nuubos = os.path.join(here, '../..')
t = tempfile.mkdtemp()
conf = t + '/config/nuubos.conf'
os.makedirs(t + '/config')
open(conf, 'w').write('NUUBOS_CONFIG_VERSION=6\nPOWER_MODE=AUTO\nLAST=line\n')
heads = ''.join('#include <%s>\n' % h for h in ('errno.h', 'fcntl.h', 'stdbool.h', 'stdio.h', 'stdlib.h', 'string.h',
                                                 'sys/file.h', 'sys/stat.h', 'unistd.h'))
def program(name, src, func):
    s = open(os.path.join(nuubos, src)).read()
    body = s[s.index('static int config_lock(void)'):]
    body = body[:body.index('\n}\n', body.index('static int %s(const char *key' % func)) + 3]
    defines = '\n'.join(re.findall(r'^#define (?:CONFIG_PATH|CONFIG_TMP|DEVICE_CONFIG)\b.*$', s, re.M)) + '\n'
    main = 'int main(int c, char **v) { char n[16]; (void)c; for (int i = 1; i <= atoi(v[2]); i++) {' \
           ' snprintf(n, sizeof(n), "%%d", i); if (%s(v[1], n)) return 1; } return 0; }\n' % func
    open(t + '/' + name + '.c', 'w').write((heads + defines + body + main).replace('/state/config', t + '/config'))
    subprocess.check_call(['gcc', '-std=c11', '-D_GNU_SOURCE', '-Wall', '-Wextra', '-Werror', '-Wno-format-truncation',
                           '-Wno-misleading-indentation', t + '/' + name + '.c', '-o', t + '/' + name])
program('audiod', 'nuubos-audio/src/audiod.c', 'update_config')
program('displayctl', 'nuubos-displayd/src/displayctl.c', 'update_config_key')
program('usersd', 'nuubos-users/src/usersd.c', 'update_config')
power = open(os.path.join(nuubos, '../../board/nuubos/common/rootfs-overlay/usr/lib/nuubos/power.sh')).read()
funcs = power[power.index('save_power_mode()\n'):]
funcs = funcs[:funcs.index('\n}\n', funcs.index('write_power_mode()\n{')) + 3]
open(t + '/power.sh', 'w').write('POWER_CONFIG=%s\npower_log() { echo "$*"; }\n%s\ni=0; while [ $i -lt 100 ]; do i=$((i+1)); save_power_mode M$i || exit 1; done\n' % (conf, funcs))

N, cut, stop = 300, [], threading.Event()
def reader():
    while not stop.is_set():
        s = open(conf).read()
        if not (s.startswith('NUUBOS_CONFIG_VERSION=6\n') and 'LAST=line\n' in s and s.endswith('\n')):
            cut.append(s)
r = threading.Thread(target=reader); r.start()
# Two displayctl at once: every step of the slider is a program of its own.
jobs = {'AUDIO': 'audiod', 'BRIGHT': 'displayctl', 'NIGHT': 'displayctl', 'LAST_USER': 'usersd'}
ps = [subprocess.Popen([t + '/' + p, k, str(N)]) for k, p in jobs.items()] + [subprocess.Popen(['sh', t + '/power.sh'])]
codes = [p.wait() for p in ps]
stop.set(); r.join()
got = dict(l.split('=', 1) for l in open(conf).read().splitlines())
want = dict({k: str(N) for k in jobs}, NUUBOS_CONFIG_VERSION='6', LAST='line', POWER_MODE='M100')
fails = 0
for what, ok in (('every writer succeeds', codes == [0] * 5), ('no change is lost', got == want),
                 ('the file is never seen cut', not cut), ('no temporary file', os.listdir(t + '/config') == ['nuubos.conf'])):
    if not ok:
        print('[FAIL]', what, codes, got if 'lost' in what else ''); fails = 1
shutil.rmtree(t)
print('[FAIL] config-writers' if fails else '[PASS] config-writers')
sys.exit(fails)
