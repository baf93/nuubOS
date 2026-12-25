#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""On the console, nuubUI stopped: which 4 KB pages of its program and libraries
a start touches up to the first picture, one line a file. order.py pages and
order.py libraries read it. debugfs has to be mounted."""
import os,subprocess,time,struct,sys,re
open('/sys/kernel/debug/fault_around_bytes','w').write('4096')
env=dict(PATH='/sbin:/usr/sbin:/bin:/usr/bin',HOME='/root',NUUBOS_COMPOSITOR='none',NUUBOS_UI_OUTPUT='kms',NUUBOS_UI_WARM='/state/cache/ui-warm',XDG_RUNTIME_DIR='/run/nuubos/wayland-runtime',LD_LIBRARY_PATH='/run/nuubos/ui-image/lib',FONTCONFIG_FILE='/run/nuubos/ui-image/fonts.conf',NUUBOS_UI_TRACE='1')
log=open('/tmp/w.log','wb'); p=subprocess.Popen(['/run/nuubos/ui-image/nuubui-home'],env=env,stdout=log,stderr=log)
while b'home shown' not in open('/tmp/w.log','rb').read(): time.sleep(0.005)
os.kill(p.pid,19)
out={}
pm=open('/proc/%d/pagemap'%p.pid,'rb')
for l in open('/proc/%d/maps'%p.pid):
    w=l.split()
    if len(w)<6 or not w[5].startswith('/'): continue
    a,b=(int(x,16) for x in w[0].split('-')); off=int(w[2],16)
    pm.seek(a//4096*8); d=pm.read((b-a)//4096*8)
    for i in range(0,len(d),8):
        if struct.unpack_from('<Q',d,i)[0]>>62: out.setdefault(w[5],set()).add(off//4096+i//8)
os.kill(p.pid,18); os.kill(p.pid,15); p.wait()
open('/sys/kernel/debug/fault_around_bytes','w').write('65536')
for f in out: print(f,' '.join(map(str,sorted(out[f]))))
