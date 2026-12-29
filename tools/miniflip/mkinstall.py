# mkinstall.py : install.img for way c; the panel is powered as the stock bootcmd does, without its 1 s wait
import os; p=os.path.expanduser('~/nuubos-diag/miniflip/build/')
panel='gpio output 73 1; sleepms 50; gpio output 73 0; sleepms 150; gpio output 73 1; sleepms 200; gpio output 85 1; bootlogo 0 0 0 0 0; mw 1f001cc0 11; gpio output 4 1'
args='console=ttyS0,115200 clk_ignore_unused root=/dev/mmcblk0p2 rootfstype=ext4 rootwait rw init=/init panic=5'
L=["setenv stock 'printenv baudrate'",
   "setenv nbpanel '%s'"%panel,
   # no "if" in this U-Boot; the mw makes bootm fail when there is no card, whatever an earlier start left in memory
   "setenv nuubos 'mw 22000000 0; fatload mmc 0 0x22000000 nuubos.img; run nbpanel; setenv bootargs %s; bootm 0x22000000'"%args,
   "setenv bootcmd 'run nuubos; run stock'","saveenv","printenv"]
old=open(p+'install-old.img','rb').read()
new=('build:nuubos-install\n\n'+'\n'.join(L)+'\n%').encode()
open(p+'install.img','wb').write(new.ljust(len(old),b'\0'))
