// SPDX-License-Identifier: GPL-2.0
/*
 * nbjump: starts another kernel from the running stock one, without writing the internal flash.
 * insmod loads and checks everything; the jump happens at the next reboot(2), once the devices are shut down.
 */
#include <linux/module.h>
#include <linux/fs.h>
#include <linux/mm.h>
#include <linux/io.h>
#include <linux/smp.h>
#include <linux/delay.h>
#include <linux/syscore_ops.h>
#include <asm/cacheflush.h>
#include <asm/setup.h>

#define SRAM_PA		0xa0000000UL
#define SRAM_OFF	0xe000		/* code */
#define SRAM_FLAG	0xeff0		/* "parked" */
#define SMPCTRL_PA	0x1f204000UL
#define WDT_PA		0x1f006000UL
#define BLOCK_ORDER	8
#define BLOCK		(PAGE_SIZE << BLOCK_ORDER)
#define MAXBLOCKS	56
#define MAGIC_PARKED	0xbabe

extern char nb_sram[], nb_sram_end[];

static char *image = "/mnt/SDCARD/nuubos/zImage";
module_param(image, charp, 0444);
static char *cmdline = "";
module_param(cmdline, charp, 0444);
static uint wdt = 0;
module_param(wdt, uint, 0444);
MODULE_PARM_DESC(wdt, "seconds before the hardware watchdog resets, 0 = leave it alone");

static void __iomem *sram, *wdt_regs;
static u32 *pgd;
static struct tag *tags;
static unsigned long entry_pa;
static struct { unsigned long va; } blk[MAXBLOCKS];

static void __noreturn go(u32 mode)
{
	register u32 r0 asm("r0") = mode;
	register u32 r1 asm("r1") = entry_pa;
	register u32 r2 asm("r2") = virt_to_phys(tags);
	register u32 r3 asm("r3") = SMPCTRL_PA;
	register u32 r4 asm("r4") = SRAM_PA + SRAM_FLAG;
	register u32 r5 asm("r5") = virt_to_phys(pgd);
	register u32 r6 asm("r6") = SRAM_PA + SRAM_OFF;
	register u32 r8 asm("r8");

	asm volatile(
	"	cpsid	aif\n"
	"	dsb\n"
	"	mrc	p15, 0, r8, c2, c0, 1\n"	/* same walk attributes as TTBR1 */
	"	ubfx	r8, r8, #0, #7\n"
	"	orr	r5, r5, r8\n"
	"	mcr	p15, 0, r5, c2, c0, 0\n"
	"	isb\n"
	"	mvn	r8, #0\n"
	"	mcr	p15, 0, r8, c3, c0, 0\n"
	"	isb\n"
	"	mov	r8, #0\n"
	"	mcr	p15, 0, r8, c8, c7, 0\n"
	"	mcr	p15, 0, r8, c7, c5, 0\n"
	"	mcr	p15, 0, r8, c7, c5, 6\n"
	"	dsb\n"
	"	isb\n"
	"	bx	r6\n"
	: "+r" (r0), "+r" (r1), "+r" (r2), "+r" (r3), "+r" (r4), "+r" (r5), "+r" (r6), "=r" (r8)
	: : "memory", "cc");
	unreachable();
}

static void park(void *unused)
{
	go(1);
}

static void nb_shutdown(void)
{
	int i, cpu = raw_smp_processor_id();

	pr_emerg("nbjump: jump to 0x%lx from cpu %d\n", entry_pa, cpu);
	if (cpu != 0) {
		pr_emerg("nbjump: not on the first core, normal restart\n");
		return;
	}
	if (num_online_cpus() > 1) {
		smp_call_function_single(1, park, NULL, 0);
		for (i = 0; i < 1000 && readl(sram + SRAM_FLAG) != MAGIC_PARKED; i++)
			udelay(1000);
		if (i == 1000) {
			pr_emerg("nbjump: the second core does not stop, normal restart\n");
			return;
		}
	}
	if (wdt_regs && wdt) {
		u32 t = min(wdt, 300u) * 12000000u;

		writew(t & 0xffff, wdt_regs + 0x10);
		writew(t >> 16, wdt_regs + 0x14);
		writew(1, wdt_regs);
	}
	go(0);
}

static struct syscore_ops nb_ops = { .shutdown = nb_shutdown };

/* physically contiguous room, larger than one page block */
static unsigned long room(int want)
{
	unsigned long start = 0;
	int n, i, j;

	for (n = 0; n < MAXBLOCKS; n++) {
		blk[n].va = __get_free_pages(GFP_KERNEL | __GFP_NOWARN | __GFP_NORETRY, BLOCK_ORDER);
		if (!blk[n].va)
			break;
	}
	for (i = 0; i < n && !start; i++) {
		int have = 0;

		for (j = 0; j < n; j++)
			if (blk[j].va >= blk[i].va && blk[j].va < blk[i].va + want * BLOCK)
				have++;
		if (have == want)
			start = blk[i].va;
	}
	for (i = 0; i < n; i++)
		if (!start || blk[i].va < start || blk[i].va >= start + want * BLOCK)
			free_pages(blk[i].va, BLOCK_ORDER);
	return start;
}

static int __init nb_init(void)
{
	const int want = 6;			/* 6 MB: kernel and device tree */
	size_t code = nb_sram_end - nb_sram, len = strlen(cmdline) + 1;
	unsigned long va;
	struct file *f;
	struct tag *t;
	loff_t pos = 0;
	u32 ttbr1;
	int n, ret = -ENOMEM;

	sram = ioremap(SRAM_PA, 0x10000);
	wdt_regs = ioremap(WDT_PA, 0x40);
	pgd = (u32 *)__get_free_pages(GFP_KERNEL, 2);
	tags = (struct tag *)get_zeroed_page(GFP_KERNEL);
	va = room(want);
	if (!sram || !wdt_regs || !pgd || !tags || !va || len > 1024) {
		pr_err("nbjump: no memory: sram %p wdt %p pgd %p tags %p image %lx\n", sram, wdt_regs, pgd, tags, va);
		goto fail;
	}

	f = filp_open(image, O_RDONLY, 0);
	if (IS_ERR(f)) {
		ret = PTR_ERR(f);
		pr_err("nbjump: cannot open %s: %d\n", image, ret);
		goto fail;
	}
	while (pos < want * BLOCK) {
		n = kernel_read(f, pos, (char *)va + pos, min_t(size_t, 65536, want * BLOCK - pos));
		if (n <= 0)
			break;
		pos += n;
	}
	filp_close(f, NULL);
	ret = -ENOEXEC;
	/* a zImage, whole, with the device tree behind it, and room left for the decompressor to grow the tree */
	if (n < 0 || pos < 0x100000 || pos > want * BLOCK - 0x20000 || ((u32 *)va)[9] != 0x016f2818)
		goto fail;
	n = ((u32 *)va)[11];
	if (((u32 *)va)[10] || n + 8 > pos || *(u32 *)(va + n) != 0xedfe0dd0 || n + be32_to_cpup((__be32 *)(va + n + 4)) > pos) {
		pr_err("nbjump: image without its device tree, or cut\n");
		goto fail;
	}
	entry_pa = virt_to_phys((void *)va);

	t = tags;
	t->hdr.tag = ATAG_CORE;
	t->hdr.size = tag_size(tag_core);
	t = tag_next(t);
	t->hdr.tag = ATAG_CMDLINE;
	t->hdr.size = (sizeof(struct tag_header) + len + 3) >> 2;
	memcpy(t->u.cmdline.cmdline, cmdline, len);
	t = tag_next(t);
	t->hdr.tag = ATAG_NONE;
	t->hdr.size = 0;

	/* our own page table: the kernel's half as it is, plus the SRAM at its physical address */
	asm("mrc p15, 0, %0, c2, c0, 1" : "=r" (ttbr1));
	memcpy(pgd, phys_to_virt(ttbr1 & ~0x3fff), 0x4000);
	pgd[SRAM_PA >> 20] = SRAM_PA | (1 << 10) | (1 << 2) | 2;	/* section, normal memory not cached */

	memcpy_toio(sram + SRAM_OFF, nb_sram, code);
	writel(0, sram + SRAM_FLAG);
	for (n = 0; n < code; n += 4)
		if (readl(sram + SRAM_OFF + n) != *(u32 *)(nb_sram + n)) {
			pr_err("nbjump: the SRAM does not keep what is written\n");
			ret = -EIO;
			goto fail;
		}
	register_syscore_ops(&nb_ops);
	pr_info("nbjump: ready, %lld bytes at 0x%lx, sram code %zu\n", pos, entry_pa, code);
	return 0;
fail:
	/* the memory stays taken on failure only until the restart that follows */
	return ret;
}

module_init(nb_init);
MODULE_LICENSE("GPL");
