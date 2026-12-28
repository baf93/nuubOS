import re,struct,sys
d=open('firmware-285-2611/uboot-30000.bin','rb').read(); base=0x23e00000
L=open('build/ub26.dis',errors='replace').read().split('\n')
for r in sys.argv[1:]:
    a,b=[int(z,16) for z in r.split('-')]; print('---',r)
    for l in L:
        m=re.match(r'^([0-9a-f]{8}):\t[0-9a-f]{8} \t(.*)',l)
        if not m: continue
        x=int(m[1],16)-base
        if a<=x<b:
            t=m[2]; q=re.search(r'@ 0x([0-9a-f]+)',t)
            if q and 'pc' in t:
                o=int(q[1],16)-base
                if 0<=o<len(d)-4:
                    v=struct.unpack_from('<I',d,o)[0]; s=''
                    if base<=v<base+len(d):
                        z=d[v-base:v-base+90].split(b'\0')[0]
                        if len(z)>2 and all(9<=c<127 for c in z): s=repr(z.decode())
                    t=t.split('@')[0]+f'={v:x} {s}'
            print(f'{x:x}: {t}')
