import re,os
def ed(p,*r):
    s=open(p).read()
    for a,b in r: assert a in s,(p,a); s=s.replace(a,b)
    open(p,'w').write(s)
ed('drivers/gpu/drm/mstar/mstar_drv.c',('#include <drm/drm_fb_helper.h>\n',''))
for p in ('drivers/irqchip/irq-msc313-pm-intc.c','drivers/irqchip/irq-msc313-pm-wakeup.c','drivers/irqchip/irq-ssd20xd-gpi.c'):
    s=open(p).read(); s=re.sub(r'irq_domain_add_linear\(([\w>-]+),',r'irq_domain_create_linear(of_fwnode_handle(\1),',s); open(p,'w').write(s)
ed('drivers/mmc/host/mstar-fcie.c',('mmc_alloc_host(sizeof(*fcie), &pdev->dev)','devm_mmc_alloc_host(&pdev->dev, sizeof(*fcie))'),('\tmmc_free_host(mmc);\n',''))
ed('drivers/pinctrl/mstar/pinctrl-msc313.c',('group->num_pins','group->grp.npins'),('group->pins[i]','group->grp.pins[i]'))
s=open('drivers/pinctrl/mstar/pinctrl-msc313-pm.c').read(); open('drivers/pinctrl/mstar/pinctrl-msc313-pm.c','w').write(re.sub(r'(#include <linux/)',r'#include <linux/of.h>\n#include <linux/of_device.h>\n\1',s,count=1))
p='drivers/pwm/pwm-msc313e.c'
ed(p,('#define to_msc313e_pwm(ptr) container_of(ptr, struct msc313e_pwm, pwmchip)','#define to_msc313e_pwm(chip) ((struct msc313e_pwm *)pwmchip_get_drvdata(chip))'),
 ('\t.get_state = msc313e_get_state,\n\t.owner = THIS_MODULE\n','\t.get_state = msc313e_get_state,\n'),
 ('\tstruct msc313e_pwm *pwm;\n\t__iomem','\tstruct msc313e_pwm *pwm;\n\tstruct pwm_chip *chip;\n\t__iomem'),
 ('''	pwm = devm_kzalloc(dev, struct_size(pwm, channels, match_data->channels), GFP_KERNEL);
	if (!pwm)
		return -ENOMEM;
''','''	chip = devm_pwmchip_alloc(dev, match_data->channels,
				  struct_size(pwm, channels, match_data->channels));
	if (IS_ERR(chip))
		return PTR_ERR(chip);
	pwm = to_msc313e_pwm(chip);
'''),
 ('''	pwm->pwmchip.dev = dev;
	pwm->pwmchip.ops = &msc313e_pwm_ops;
	pwm->pwmchip.npwm = match_data->channels;

	platform_set_drvdata(pdev, pwm);

	return devm_pwmchip_add(dev, &pwm->pwmchip);''','''	chip->ops = &msc313e_pwm_ops;

	return devm_pwmchip_add(dev, chip);'''))
s=open(p).read(); s=re.sub(r'\tstruct pwm_chip pwmchip;\n','',s); open(p,'w').write(s)
ed('drivers/rtc/rtc-ssd20xd-rtcpwc.c',('(of, ms_rtc_of_match_table)','(of, ssd20xd_rtcpwc_of_match_table)'))
ed('sound/soc/mstar/msc313-bach.c',('.pcm_construct\t=','.pcm_new\t='))
os.remove('drivers/misc/dt-dummy-irq.c')
