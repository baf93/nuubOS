; nuubOS QA test ROM (Amstrad CPC, sdasz80, loaded at 0x4000 by the .sna
; mkrom.py writes): border and pen 0 (the whole empty screen) step through
; the hardware colours, once per 8 frames (VSYNC from PPI port B).
	.area _HEADER (ABS)
	.org 0x4000
	di
	ld sp,#0xBFF0
	ld e,#0
loop:	ld b,#0xF5
w1:	in a,(c)		; PPI port B bit 0 = VSYNC
	rra
	jr nc,w1
	ld a,e
	rrca
	rrca
	rrca
	and #0x1F
	or #0x40
	ld d,a
	ld bc,#0x7F10		; gate array: pen 16 (border)
	out (c),c
	out (c),d
	ld c,#0x00		; pen 0
	out (c),c
	out (c),d
	inc e
	ld b,#0xF5
w2:	in a,(c)
	rra
	jr c,w2
	jr loop
