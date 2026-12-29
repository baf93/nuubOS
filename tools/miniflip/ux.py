# ux.py ELF DIS PATTERN [before after] : user program disassembly around the use of strings; literals resolved
import re,struct,sys
elf,dis,pat=sys.argv[1:4]; bf,af=[int(x) for x in (sys.argv[4:6] or (25,25))]
d=open(elf,'rb').read(); ph,=struct.unpack_from('<I',d,28); n,=struct.unpack_from('<H',d,44)
seg=[struct.unpack_from('<8I',d,ph+32*i) for i in range(n)]; seg=[(s[2],s[1],s[4]) for s in seg if s[0]==1]
def off(a):
    for v,o,s in seg:
        if v<=a<v+s: return a-v+o
def st(a):
    o=off(a)
    if o is None: return None
    z=d[o:o+90].split(b'\0')[0]
    return z.decode() if len(z)>=2 and all(9<=c<127 for c in z) else None
L=open(dis,errors='replace').read().split('\n'); out=[]; lo={}
for l in L:
    m=re.search(r'movw\s+(\w+), #(\d+)',l)
    if m: lo[m[1]]=int(m[2])
    m=re.search(r'movt\s+(\w+), #(\d+)',l); x=''
    if m and m[1] in lo:
        v=int(m[2])<<16|lo[m[1]]; x=f'   ={v:x} {st(v)!r}'
    m=re.search(r'\(([0-9a-f]+) <.*\)$',l)
    if m and 'ldr' in l:
        o=off(int(m[1],16))
        if o is not None:
            v,=struct.unpack_from('<I',d,o); x=f'   ={v:x} {st(v)!r}'
    out.append(re.sub(r'\t[0-9a-f]{4}( [0-9a-f]{4}|[0-9a-f]{4})?\s*\t','\t',l)+x)
last=-1
for i,l in enumerate(out):
    if re.search(pat,l.split('   =')[-1]) and '   =' in l:
        a=max(i-bf,last+1); 
        for j in range(a,i+af): print(out[j])
        last=i+af-1; print('-----')
