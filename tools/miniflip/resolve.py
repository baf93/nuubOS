import re
def sub(p,a,b,n=1):
    s=open(p).read(); assert a in s,(p,a); open(p,'w').write(s.replace(a,b,n))
def app(p,t): 
    s=open(p).read(); open(p,'w').write(s.rstrip('\n')+'\n'+t+'\n')
app('drivers/char/hw_random/Makefile','obj-$(CONFIG_HW_RANDOM_MSC313) += msc313-rng.o')
app('drivers/iio/adc/Makefile','obj-$(CONFIG_MSC313E_SAR) += msc313e_sar.o')
app('drivers/irqchip/Makefile','obj-$(CONFIG_SSD20XD_GPI)\t\t+= irq-ssd20xd-gpi.o\nobj-$(CONFIG_MSC313_PM_INTC)\t\t+= irq-msc313-pm-intc.o irq-msc313-pm-wakeup.o')
app('drivers/gpu/drm/Makefile','obj-$(CONFIG_DRM_MSTAR) += mstar/')
app('drivers/pinctrl/Makefile','obj-y\t\t\t\t+= mstar/')
app('drivers/regulator/Makefile','obj-$(CONFIG_REGULATOR_MSC313_PM) += msc313-pm.o')
app('drivers/rtc/Makefile','obj-$(CONFIG_RTC_DRV_SSD20XD_RTCPWC) += rtc-ssd20xd-rtcpwc.o')
app('drivers/spi/Makefile','obj-$(CONFIG_SPI_MSC313)\t\t+= spi-msc313.o')
s=open('drivers/gpu/drm/Kconfig').read(); i=s.index('source "drivers/gpu/drm/m'); open('drivers/gpu/drm/Kconfig','w').write(s[:i]+'source "drivers/gpu/drm/mstar/Kconfig"\n'+s[i:])
s=open('drivers/phy/Kconfig').read(); i=s.index('source "drivers/phy/mscc/Kconfig"'); open('drivers/phy/Kconfig','w').write(s[:i]+'source "drivers/phy/mstar/Kconfig"\n'+s[i:])
s=open('drivers/phy/Makefile').read(); m=re.search(r'^.*mscc/.*\n',s,re.M); open('drivers/phy/Makefile','w').write(s[:m.start()]+m[0]+m[0].replace('mscc/','mstar/')+s[m.end():])
p='drivers/mfd/syscon.c'
sub(p,'syscon_config.val_bits = reg_io_width * 8;','syscon_config.val_bits = val_bits;\n\tsyscon_config.use_raw_spinlock = of_property_read_bool(np, "use-raw-spinlock");')
p='drivers/gpio/gpio-msc313.c'
sub(p,'#include <linux/types.h>\n','#include <linux/types.h>\n#include <linux/irq.h>\n#include <linux/irqdomain.h>\n#include <linux/pm.h>\n#include <linux/spinlock.h>\n')
