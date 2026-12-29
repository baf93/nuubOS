/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Runs from the on-chip SRAM, mapped 1:1, interrupts off.
 * r0: 0 = start the new kernel, 1 = park (second core); r1: entry; r2: tags; r3: smpctrl, physical; r4: "parked" flag
 */
	.text
	.arm
	.align	5
	.globl	nb_sram, nb_sram_end
nb_sram:
	mov	r8, r0
	mov	r9, r1
	mov	r10, r2
	mov	r11, r3
	mov	r12, r4
	mrc	p15, 0, r0, c1, c0, 0
	bic	r0, r0, #(1 << 2)		@ data cache off, then clean it
	mcr	p15, 0, r0, c1, c0, 0
	isb
	dmb
	mrc	p15, 1, r0, c0, c0, 1		@ CLIDR
	cmp	r8, #0
	ubfxeq	r3, r0, #24, #3			@ first core: every level (LoC)
	ubfxne	r3, r0, #21, #3			@ second core: only its own (LoUIS)
	mov	r3, r3, lsl #1
	mov	r14, #0				@ level * 2
1:	cmp	r14, r3
	bge	5f
	add	r2, r14, r14, lsr #1
	mov	r1, r0, lsr r2
	and	r1, r1, #7
	cmp	r1, #2
	blt	4f
	mcr	p15, 2, r14, c0, c0, 0		@ CSSELR
	isb
	mrc	p15, 1, r1, c0, c0, 0		@ CCSIDR
	and	r2, r1, #7
	add	r2, r2, #4			@ log2 line
	ubfx	r4, r1, #3, #10			@ ways - 1
	clz	r5, r4				@ way shift
	ubfx	r7, r1, #13, #15		@ sets - 1
2:	mov	r6, r4
3:	orr	r1, r14, r6, lsl r5
	orr	r1, r1, r7, lsl r2
	mcr	p15, 0, r1, c7, c14, 2		@ clean and invalidate by set/way
	subs	r6, r6, #1
	bge	3b
	subs	r7, r7, #1
	bge	2b
4:	add	r14, r14, #2
	b	1b
5:	mov	r0, #0
	mcr	p15, 2, r0, c0, c0, 0
	dsb
	isb
	mrc	p15, 0, r0, c1, c0, 0
	bic	r0, r0, #0x1000			@ I
	bic	r0, r0, #0x0800			@ Z
	bic	r0, r0, #0x0007			@ C A M
	bic	r0, r0, #(1 << 30)		@ TE
	mcr	p15, 0, r0, c1, c0, 0
	isb
	mov	r0, #0
	mcr	p15, 0, r0, c8, c7, 0		@ TLB
	mcr	p15, 0, r0, c7, c5, 0		@ instruction cache
	mcr	p15, 0, r0, c7, c5, 6		@ branch predictor
	dsb
	isb
	cmp	r8, #0
	bne	6f
	mov	r0, #0
	mvn	r1, #0
	mov	r2, r10
	bx	r9

	/* what the boot ROM does with the second core: wait for an address */
6:	mov	r0, #0
	strh	r0, [r11, #0x58]
	dsb
	movw	r1, #0xbabe
	str	r1, [r12]
	dsb
7:	mov	r0, #64
8:	subs	r0, r0, #1
	bne	8b
	ldrh	r0, [r11, #0x58]
	cmp	r0, r1
	bne	7b
	ldrh	r0, [r11, #0x50]
	ldrh	r2, [r11, #0x4c]
	orr	r0, r0, r2, lsl #16
	dsb
	isb
	bx	r0
	.ltorg
nb_sram_end:
