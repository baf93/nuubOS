# 6.5 -> 7.4 kernel interfaces, over the files the port adds
import re,subprocess,os
fs=[f for f in subprocess.run("git diff --name-only; git ls-files -o --exclude-standard",shell=True,capture_output=True,text=True).stdout.split() if f.endswith('.c')]
for f in fs:
    s=o=open(f).read()
    s=s.replace('del_timer(','timer_delete(').replace('from_timer(','timer_container_of(').replace('of_node_to_fwnode(','of_fwnode_handle(')
    # remove() returns nothing now
    def rm(m):
        b=m[0].replace('static int','static void',1); b=re.sub(r'\n\n?\treturn 0;\n}','\n}',b); return re.sub(r'\n\tint ret;\n(?![^}]*\bret\b)','\n',b)
    s=re.sub(r'static int \w*remove\(struct platform_device \*\w+\)\n\{.*?\n\}',rm,s,flags=re.S)
    if 'platform_d' in s and '<linux/platform_device.h>' not in s: s=re.sub(r'(#include <linux/)',r'#include <linux/platform_device.h>\n\1',s,count=1)
    if 'gpu/drm/mstar' in f:
        s=s.replace('struct drm_atomic_state','struct drm_atomic_commit')
        s=re.sub(r'\.reset(\s*)= drm_atomic_helper_(plane|crtc)_reset',r'.atomic_create_state = drm_atomic_helper_\2_create_state',s)
        if re.search(r'\bof_(device_get|property)',s):
            for h in ('linux/of.h','linux/of_device.h'):
                if h not in s: s=re.sub(r'(#include <linux/)',f'#include <{h}>\n\\1',s,count=1)
    if s!=o: open(f,'w').write(s)
def ed(p,*r):
    s=open(p).read()
    for a,b in r: assert a in s,(p,a); s=s.replace(a,b)
    open(p,'w').write(s)
D='drivers/gpu/drm/mstar/'
ed(D+'mstar_drv.c',('#include <drm/drm_fbdev_generic.h>','#include <drm/clients/drm_client_setup.h>\n#include <drm/drm_fbdev_dma.h>'),('\t.date = "20210706",\n',''),('\tDRM_GEM_DMA_DRIVER_OPS,','\tDRM_GEM_DMA_DRIVER_OPS,\n\tDRM_FBDEV_DMA_DRIVER_OPS,'),('drm_fbdev_generic_setup(drm, 16)','drm_client_setup_with_color_mode(drm, 16)'))
s=open(D+'mstar_dsi.c').read()
s=re.sub(r'static void mstar_dsi_bridge_(disable|enable)\(.*?\n}\n\n','',s,flags=re.S)
s=s.replace('\t.disable = mstar_dsi_bridge_disable,\n\t.enable = mstar_dsi_bridge_enable,\n','')
s=s.replace('mstar_dsi_bridge_attach(struct drm_bridge *bridge,\n','mstar_dsi_bridge_attach(struct drm_bridge *bridge,\n\t\t\t\t struct drm_encoder *encoder,\n').replace('drm_bridge_attach(bridge->encoder, dsi->next_bridge','drm_bridge_attach(encoder, dsi->next_bridge')
s=s.replace('static const struct drm_bridge_funcs mstar_dsi','static const struct drm_encoder_funcs mstar_dsi_encoder_funcs = {\n\t.destroy = drm_encoder_cleanup,\n};\n\nstatic const struct drm_bridge_funcs mstar_dsi',1)
s=re.sub(r'drm_simple_encoder_init\(drm, &dsi->encoder,\s*DRM_MODE_ENCODER_DSI\)','drm_encoder_init(drm, &dsi->encoder, &mstar_dsi_encoder_funcs,\n\t\t\t       DRM_MODE_ENCODER_DSI, NULL)',s)
open(D+'mstar_dsi.c','w').write(s)
os.remove(D+'mstar_hdmi.c')
ed(D+'Makefile',('mstar_drv.o \\\n\t\t\t\t   mstar_hdmi.o','mstar_drv.o'))
ed(D+'Kconfig',('\tselect DRM_KMS_DMA_HELPER\n','\tselect DRM_CLIENT_SELECTION\n\tselect DRM_DISPLAY_HELPER\n\tselect DRM_BRIDGE_CONNECTOR\n'))
for p in ('drivers/gpio/gpio-msc313-pm.c','drivers/iio/adc/msc313e_sar.c'):
    s=open(p).read(); n=re.search(r'(?:->|\.)set\s*=\s*(\w+)',s)[1]
    m=re.search(r'static void '+n+r'\(.*?\n}\n',s,re.S); b=m[0].replace('static void','static int',1); b=re.sub(r'\breturn;','return 0;',b)[:-2]+'\n\treturn 0;\n}\n'
    open(p,'w').write(s[:m.start()]+b+s[m.end():]); print(p,b)
for p,l in (('drivers/gpio/Makefile','gpio-ssd210'),('drivers/regulator/Makefile','ea3056'),('drivers/pinctrl/mstar/Makefile','ssd210'),('drivers/spi/Makefile','spi-msc313-isp')):
    s=open(p).read(); open(p,'w').write(''.join(x for x in s.splitlines(1) if l not in x))
