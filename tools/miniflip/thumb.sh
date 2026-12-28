#!/bin/bash
# thumb.sh START END : Thumb disassembly of the Flip's kernel, literals resolved
cd ~/nuubos-diag/miniflip; docker run --rm -v "$PWD":/w miniflip-dev:1 arm-linux-gnueabihf-objdump -D -b binary -marm -Mforce-thumb --adjust-vma=0xC0008000 --start-address=$1 --stop-address=$2 /w/firmware-285/kernel-0.bin | tail -n +8 | cut -f1,3- | python3 -I -c "
import sys,re,struct
d=open('firmware-285/kernel-0.bin','rb').read(); B=0xC0008000
for l in sys.stdin:
    l=l.rstrip(); q=re.search(r'\(?0x(c0[0-9a-f]+)\)?\$',l)
    if q and 'pc' in l:
        v=struct.unpack_from('<I',d,int(q[1],16)-B)[0]; s=''
        if B<=v<B+len(d):
            z=d[v-B:v-B+80].split(b'\0')[0]
            if len(z)>3 and all(9<=c<127 for c in z): s=repr(z.decode())
        l+=f'   ={v:x} {s}'
    print(l)"
