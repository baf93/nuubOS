// SPDX-License-Identifier: GPL-2.0
/*
 * The stock system loads every boot/<name>.ko of the card before its menu.
 * This one only runs our start script. When the script comes back, nuubOS has
 * not started: the module does not stay and the stock system goes on.
 */
#include <linux/module.h>
#include <linux/kmod.h>

static int __init nuubos_init(void)
{
	static char *argv[] = { "/bin/sh", "/mnt/SDCARD/nuubos/start.sh", NULL };
	static char *envp[] = { "HOME=/", "PATH=/sbin:/usr/sbin:/bin:/usr/bin", NULL };
	int ret = call_usermodehelper(argv[0], argv, envp, UMH_WAIT_PROC);

	pr_info("nuubos: start script: %d\n", ret);
	return -ENODEV;
}
module_init(nuubos_init);
MODULE_LICENSE("GPL");
