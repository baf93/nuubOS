import re,lzma,struct,zlib,sys
d=open('miyoo285_fw.img','rb').read()
b=d[0x4000:0x4000+0x5f000]; k=d[0x63000:0x63000+0x1dc8e8]
def imgs(x,n):
    for m in re.finditer(b'\x27\x05\x19\x56',x):
        o=m.start(); h=struct.unpack('>7I4B32s',x[o:o+64]); print(n,hex(o),'size',h[3],'load',hex(h[4]),'ep',hex(h[5]),'comp',h[10],h[11].strip(b'\0'))
        body=x[o+64:o+64+h[3]]
        for off in [0]+[q.start() for q in re.finditer(b'\xfd7zXZ\0',body)][:3]:
            try:
                r=lzma.LZMADecompressor().decompress(body[off:]); open(f'{n}-{o:x}.bin','wb').write(r); print('  unpacked',len(r)); return r
            except Exception as e: pass
        open(f'{n}-{o:x}.raw','wb').write(body); 
        return body
u=imgs(b,'uboot'); kk=imgs(k,'kernel')
if u:
    for m in re.finditer(rb'[\x09\x0a\x0d\x20-\x7e]{5,}',u):
        s=m.group()
        if re.search(rb'sdstar|miyoo|Upgrade|upgrade|U-Boot 20|bootdelay|fatload|kexec|charg|signature|verify|auth|%s',s,re.I): print(hex(m.start()),s[:300])
if kk:
    for p in (rb'Linux version [^\0]{0,150}',rb'IKCFG_ST',rb'vermagic=[^\0]*'):
        for m in list(re.finditer(p,kk))[:3]: print(hex(m.start()),m.group())
    i=kk.find(b'IKCFG_ST')
    if i>=0: open('kernel.config','wb').write(zlib.decompressobj(31).decompress(kk[i+8:]))
