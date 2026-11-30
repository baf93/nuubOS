#!/usr/bin/env python3
"""D-REGIONALD: nuubos-regionald in the host sandbox: time zone list and
change (/etc/localtime, /etc/timezone, Wi-Fi country follows), keyboard
list, automatic time persisted, manual time refused while automatic and
with a bad format. Clock setting, loadkeys and network sync need the
console: REG-1 writes the current values back there."""
# covers: daemon:regionald:STATUS daemon:regionald:SUBSCRIBE daemon:regionald:LIST_TIMEZONES daemon:regionald:LIST_KEYBOARDS daemon:regionald:SET_TIMEZONE daemon:regionald:SET_AUTOMATIC_TIME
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

d = sandbox.Daemon('regionald')
try:
    d.start()
    c = d.cmd
    st = c('STATUS')
    check('STATUS has zone, keyboard, automatic time, date', all(kv(st, k) is not None for k in ('timezone', 'keyboard_layout', 'automatic_time', 'local_date', 'local_time')))
    zones = c('LIST_TIMEZONES')
    check('LIST_TIMEZONES: hundreds of zones incl. Europe/Rome and Asia/Tokyo', zones.count('zone=') > 200 and 'zone=Europe/Rome' in zones and 'zone=Asia/Tokyo' in zones)
    kbs = c('LIST_KEYBOARDS')
    check('LIST_KEYBOARDS: us, it, fr, de', all('keyboard=%s\t' % k in kbs for k in ('us', 'it', 'fr', 'de')))
    check('SET_TIMEZONE Asia/Tokyo', c('SET_TIMEZONE\tAsia/Tokyo') == 'OK\n')
    st = c('STATUS')
    check('zone and Wi-Fi country follow', kv(st, 'timezone') == 'Asia/Tokyo' and kv(st, 'wifi_country') == 'JP')
    check('/etc/localtime and /etc/timezone written', os.readlink(d.path('/etc/localtime')).endswith('Asia/Tokyo') and open(d.path('/etc/timezone')).read().strip() == 'Asia/Tokyo')
    for bad in ('Mars/Base', '../etc/passwd', 'Europe/Rome;rm', ''):
        check('SET_TIMEZONE %r refused' % bad, c('SET_TIMEZONE\t' + bad).startswith('ERR'))
    check('zone unchanged after the refusals', kv(c('STATUS'), 'timezone') == 'Asia/Tokyo')
    check('SET_AUTOMATIC_TIME 0', c('SET_AUTOMATIC_TIME\t0') == 'OK\n' and kv(c('STATUS'), 'automatic_time') == '0')
    check('SET_AUTOMATIC_TIME bad value refused', c('SET_AUTOMATIC_TIME\t2').startswith('ERR value'))
    check('SET_LOCAL_TIME bad format refused', c('SET_LOCAL_TIME\tyesterday').startswith('ERR'))
    check('SET_KEYBOARD unknown layout refused', c('SET_KEYBOARD\tqa;x').startswith('ERR'))
    check('settings saved', 'Asia/Tokyo' in open(d.path('/state/config/regional.conf')).read())
    d.restart()
    st = d.cmd('STATUS')
    check('after restart: zone and automatic time kept', kv(st, 'timezone') == 'Asia/Tokyo' and kv(st, 'automatic_time') == '0')
    check('SET_AUTOMATIC_TIME 1 again', d.cmd('SET_AUTOMATIC_TIME\t1', timeout=8) == 'OK\n')
    check('SET_LOCAL_TIME refused while automatic', d.cmd('SET_LOCAL_TIME\t2026-11-30 10:00').startswith('ERR automatic'))
    check('SUBSCRIBE first snapshot', 'timezone=Asia/Tokyo' in d.cmd('SUBSCRIBE', timeout=1))
    check('unknown command answered', d.cmd('QA_NOPE').startswith('ERR unknown'))
    check('still running', d.alive())
finally:
    d.stop()
sys.exit(1 if FAILS else 0)
