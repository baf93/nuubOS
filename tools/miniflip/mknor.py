# Flash image of a Flip as the official updater would leave it.
import struct,zlib,re,sys
d=open('/w/firmware-285/miyoo285_fw.img','rb').read()
nor=bytearray(b'\xff'*0x1000000); nor[0:0x5f000]=d[0x4000:0x4000+0x5f000]
# MXP table: print records
t=nor[0x20000:0x21000]
parts={}
for i in range(0,len(t),128):
    r=t[i:i+128]
    if r[:3]!=b'MXP' : continue
    print(i//128, r[:8], [hex(x) for x in struct.unpack('<7I',r[4:32])], re.findall(rb'[\w./]{2,}',r[8:]))
open('/w/build/nor-boot.bin','wb').write(nor)
