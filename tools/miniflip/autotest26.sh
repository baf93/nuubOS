#!/bin/bash
# autotest.sh : automatic start from the card (way c): install, start, no card, broken kernel, restore
cd ~/nuubos-diag/miniflip/build26
card(){ rm -f $1; truncate -s 64M $1; echo 'start=2048, type=c' | sfdisk -q $1; mkfs.vfat -F 32 --offset 2048 $1 $((63*1024)) >/dev/null; [ -z "$2" ] || mcopy -i $1@@1M $2 ::$3; }
D(){ docker run --rm --cpus 6 -u $(id -u):$(id -g) -e HOME=/tmp -v "$PWD/..":/w miniflip-dev:1 bash -c "cd /w; $1"; }
card c-install.img install.img miyoo285_fw.img; card c-restore.img restore.img miyoo285_fw.img
head -c 3000000 uImageF > broken.bin; card c-broken.img broken.bin nuubos.img
cp nor-flip26.bin auto-install.bin; D './auto26.sh install 40 "SigmaStar #" c-install.img'
for s in start nocard broken restore; do cp auto-install.bin auto-$s.bin; done
rm -f c-start.img; cp sd-sysf.img c-start.img; mdel -i c-start.img@@1M ::miyoo285_fw.img
D './auto26.sh start 60 "T END|Kernel panic" c-start.img & ./auto26.sh nocard 40 "baudrate=" & ./auto26.sh broken 40 "baudrate=" c-broken.img & ./auto26.sh restore 40 "SigmaStar #" c-restore.img & wait'
python3 -I - <<'P'
import zlib
def env(f):
    d=open(f,'rb').read(); e=d[0x5f000:0x60000]; ok=zlib.crc32(e[4:])==int.from_bytes(e[:4],'little')
    return d,ok,dict(x.split(b'=',1) for x in e[4:].split(b'\0\0')[0].split(b'\0') if b'=' in x)
o,_,oe=env('nor-flip26.bin')
for s in 'install start nocard broken restore'.split():
    d,ok,e=env(f'auto-{s}.bin'); out=d[:0x5f000]==o[:0x5f000] and d[0x60000:]==o[0x60000:]
    diff={k.decode():e.get(k,b'-').decode()[:60] for k in set(e)|set(oe) if e.get(k)!=oe.get(k)}
    log=open(f's-auto-{s}.log','rb').read(); print(f"## {s}: crc {ok}, rest of flash untouched {out}, linux {b'Linux version' in log}, end {b'T END' in log}, original start {b'baudrate=115200' in log.split(b'autoboot')[-1]}\n   env changes: {diff}")
P
