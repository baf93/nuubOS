import re,struct,sys,subprocess,os
f='firmware-285/kernel-0.bin'; d=open(f,'rb').read(); B=0xC0008000
def imm(h1,h2): return ((h1&0xf)<<12)|((h1>>10&1)<<11)|((h2>>12&7)<<8)|(h2&0xff)
want={}
for s in (b'hall_mh248_probe gpio_pin',b'hall_mh248_interrupt gpio_value',b'gpio-keys-polled',b'pwrkeyval',b'button_config'):
    i=-1
    while (i:=d.find(s,i+1))>=0:
        j=i
        while d[j-1]!=0 and i-j<8: j-=1
        want[B+j]=s; want[B+i]=s
# thumb movw/movt pairs + arm pairs + literal words
hits=[]; last={}
hw=struct.unpack('<%dH'%(len(d)//2),d)
for k in range(0,len(hw)-1):
    a,b=hw[k],hw[k+1]
    if (a&0xfbf0)==0xf240 and not b&0x8000: last[b>>8&15]=(k,imm(a,b))
    elif (a&0xfbf0)==0xf2c0 and not b&0x8000:
        r=b>>8&15
        if r in last and k-last[r][0]<40:
            v=imm(a,b)<<16|last[r][1]
            if v in want: hits.append(('thumb',k*2,want[v]))
w=struct.unpack('<%dI'%(len(d)//4),d); last={}
for k,x in enumerate(w):
    if (x&0x0ff00000)==0x03000000: last[x>>12&15]=(k,(x>>4&0xf000)|(x&0xfff))
    elif (x&0x0ff00000)==0x03400000:
        r=x>>12&15
        if r in last and k-last[r][0]<20:
            v=((x>>4&0xf000)|(x&0xfff))<<16|last[r][1]
            if v in want: hits.append(('arm',k*4,want[v]))
    if x in want: hits.append(('word',k*4,want[x]))
for h in hits: print(h[0],hex(h[1]),h[2])
