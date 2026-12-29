# mknor354.py : the Mini Plus' official flash from its update file; environment as its script sets it, crc included
import os,re,struct,zlib
p=os.path.expanduser('~/nuubos-diag/miniflip/'); d=open(p+'firmware-354/fw.img','rb').read(); ref=open(p+'stock/nor.bin','rb').read()
n=bytearray(b'\xff'*len(ref))
def put(a,o,s): n[a:a+s]=d[o:o+s]
put(0,0x4000,0x5f000); put(0x60000,0x63000,0x1d7728); put(0x270000,0xf44000,0x1774c); put(0x290000,0x23b000,0x1b4000); put(0x450000,0x3ef000,0x336000); put(0x7c0000,0x725000,0x74f000); put(0xf30000,0xe74000,0xd0000)
env=dict(x.split(b'=',1) for x in ref[0x5f004:0x60000].split(b'\0') if b'=' in x)
s=d[:0x4000]
for k in (b'bootcmd',b'dispout',b'miyoo_version',b'bootargs'):
    v=re.findall(rb'setenv '+k+rb' ([^\n]*)',s)[-1].strip().strip(b"'").strip(); env[k]=v
e=b'\0'.join(k+b'='+v for k,v in env.items())+b'\0\0'; e=e.ljust(0xffc,b'\0'); n[0x5f000:0x60000]=struct.pack('<I',zlib.crc32(e))+e
open(p+'stock354/nor.bin','wb').write(n)
print('mxp same', ref[0x20000:0x21000]==bytes(n[0x20000:0x21000]), 'squashfs', [n[a:a+4] for a in (0x290000,0x450000,0x7c0000)], env[b'dispout'], env[b'miyoo_version'], {k:v for k,v in env.items() if b'sf_' in k or b'Image' in k})
