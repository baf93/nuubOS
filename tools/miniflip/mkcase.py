import zlib
import os; p=os.path.expanduser('~/nuubos-diag/miniflip/build/'); nor=bytearray(open(p+'nor-boot.bin','rb').read())
env={'bootdelay':'0','baudrate':'115200','miyoo_version':'202510011046','SdUpgradeImage':'miyoo285_fw.img','bootcmd':'printenv baudrate'}
e=b'\0'.join(f'{k}={v}'.encode() for k,v in env.items())+b'\0\0'; e=e.ljust(0x1000-4,b'\0')
good=bytearray(nor); good[0x5f000:0x60000]=zlib.crc32(e).to_bytes(4,'little')+e
open(p+'nor-good.bin','wb').write(good)
bad=bytearray(good); bad[0x5f800:0x60000]=b'\xff'*0x800; open(p+'nor-torn.bin','wb').write(bad)   # half written
def img(n,build,lines): open(p+n,'wb').write(('build:'+build+'\n\n'+'\n'.join(lines)+'\n%').encode().ljust(0x5000,b'\0'))
img('same.img','202510011046',['printenv SdUpgradeImage','printenv miyoo_version'])
img('diff.img','nuubos1',['printenv SdUpgradeImage','printenv miyoo_version'])
