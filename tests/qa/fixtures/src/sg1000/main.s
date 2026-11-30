; nuubOS QA test ROM (SG-1000, sdasz80): display on, empty (transparent)
; screen, the VDP backdrop colour steps every 16 frames.
	.area _HEADER (ABS)
	.org 0
	di
	im 1
	ld sp,#0xC3F0
	xor a
	out (#0xBF),a
	ld a,#0x80		; R0 = 0: Graphics I
	out (#0xBF),a
	ld a,#0xC0
	out (#0xBF),a
	ld a,#0x81		; R1 = 0xC0: 16 KB, display on
	out (#0xBF),a
	ld b,#0
loop:	in a,(#0xBF)		; status: bit 7 = frame done
	and #0x80
	jr z,loop
	ld a,b
	rrca
	rrca
	rrca
	rrca
	and #0x0F
	out (#0xBF),a
	ld a,#0x87		; R7 = backdrop colour
	out (#0xBF),a
	inc b
	jr loop
