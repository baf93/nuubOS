#!/usr/bin/env python3
"""D-SYSTEMD: nuubos-systemd (power and system settings) in the host sandbox:
every setting is validated, shown in STATUS, persisted and reloaded after a
restart; RESET SYSTEM SETTINGS restores the defaults; PERF/ACTIVITY; what
needs hardware (charge limit, SD2, sleep/restart/poweroff) answers cleanly
here and is tested on the console (PWR-1, STO-1)."""
# covers: daemon:systemd:STATUS daemon:systemd:SUBSCRIBE daemon:systemd:SET daemon:systemd:RESET daemon:systemd:PERF daemon:systemd:ACTIVITY daemon:systemd:STORAGE
import os, sys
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

SETS = [('SLEEP 5', 'sleep_after_min', '5'), ('HYPERSLEEP 0', 'hypersleep', '0'), ('PROFILE battery-saver', 'profile.requested', 'battery-saver'),
        ('AUTO_BATTERY 30', 'auto_battery.threshold', '30'), ('FAST_STARTUP 0', 'fast_startup', '0'),
        ('POWER_KEY_SLEEP 2', 'power_key_sleep', '2'), ('LID_WAKE 0', 'lid_wake', '0'), ('HDMI_5V 0', 'hdmi_5v', '0')]
BAD = ['POWER_KEY_SLEEP 3', 'POWER_KEY_SLEEP -1', 'SLEEP 999', 'SLEEP -1', 'PROFILE turbo', 'AUTO_BATTERY 90', 'HYPERSLEEP 2', 'FAST_STARTUP x', 'LID_WAKE 7', 'POWER_ON_HOLD 300', 'POWER_ON_HOLD 0', 'HDMI_5V 2']

d = sandbox.Daemon('systemd')
try:
    d.start()
    c = d.cmd
    st0 = c('STATUS')
    check('STATUS protocol=1 and defaults', kv(st0, 'protocol') == '1' and kv(st0, 'sleep_after_min') == '10' and kv(st0, 'hypersleep') == '1' and kv(st0, 'fast_startup') == '1' and kv(st0, 'power_key_sleep') == '1')
    for cmd, key, val in SETS:
        r = c('SET ' + cmd)
        check('SET %s -> OK (%s)' % (cmd, r.strip()), r == 'OK\n')
    st = c('STATUS')
    for cmd, key, val in SETS:
        check('STATUS %s=%s' % (key, val), kv(st, key) == val)
    for cmd in BAD:
        check('SET %s refused' % cmd, c('SET ' + cmd).startswith('ERR'))
    check('values kept after the refusals', c('STATUS') == st or kv(c('STATUS'), 'sleep_after_min') == '5')
    check('config file written', os.path.exists(d.path('/state/config/nuubos-system.conf')))
    d.restart()
    st2 = d.cmd('STATUS')
    for cmd, key, val in SETS:
        check('after restart %s=%s' % (key, val), kv(st2, key) == val)
    # The other owners' resets (audioctl, displayctl, inputctl, Controllers,
    # sd2-backup) are not in the sandbox: "incomplete" is expected here; each
    # must still be attempted. Never run on the console (user settings).
    r = d.cmd('RESET SYSTEM SETTINGS', timeout=10)
    check('RESET SYSTEM SETTINGS answers (%s)' % r.strip(), r in ('OK\n', 'ERR reset incomplete\n'))
    log = open(d.tmp + '/daemon.log').read()
    check('RESET attempts audio, display, input, controllers, SD2 backup', all(('reset: ' + k) in log or r == 'OK\n' for k in ('audio', 'display', 'input bindings', 'controller mappings', 'SD2 backup')))
    st3 = d.cmd('STATUS')
    check('defaults back after RESET', kv(st3, 'sleep_after_min') == '10' and kv(st3, 'hypersleep') == '1' and kv(st3, 'profile.requested') == 'auto')
    perf = d.cmd('PERF')
    check('PERF lists cpu/gpu/temp/battery/mem', all(k + '=' in perf for k in ('cpu.load_pct', 'gpu.freq_hz', 'temp.cpu_millic', 'battery.percent', 'mem.used_mib')))
    check('ACTIVITY', d.cmd('ACTIVITY') == 'OK\n')
    check('SET CHARGE_LIMIT without hardware support refused', d.cmd('SET CHARGE_LIMIT 90').startswith('ERR unsupported'))
    check('SET POWER_ON_HOLD without the PMIC says so and keeps the value', d.cmd('SET POWER_ON_HOLD 128').startswith('ERR apply') and kv(d.cmd('STATUS'), 'power_on_hold') == '512')
    check('SET HDMI_5V 1 without the hdmi-5v output refused', d.cmd('SET HDMI_5V 1').startswith('ERR unsupported'))
    st = d.cmd('STATUS')
    check('STATUS hdmi_5v.supported=0 and hdmi_5v.on=0 here', kv(st, 'hdmi_5v.supported') == '0' and kv(st, 'hdmi_5v.on') == '0')
    r = d.cmd('STORAGE SD2 EJECT')
    check('STORAGE SD2 EJECT without a card answers ERR (%s)' % r.strip(), r.startswith('ERR'))
    check('SUBSCRIBE first snapshot', 'protocol=1' in d.cmd('SUBSCRIBE', timeout=1))
    check('unknown command answered', d.cmd('QA_NOPE').startswith('ERR'))
    check('still running', d.alive())
finally:
    d.stop()
sys.exit(1 if FAILS else 0)
