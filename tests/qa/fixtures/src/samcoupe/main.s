; nuubOS QA test ROM (SAM Coupé, sdasz80): a boot sector. BOOT (F9) loads
; track 4 sector 1 at 0x8000, finds "BOOT" at offset 0x100 and runs 0x8009.
; The border (port 0xFE) and all 16 palette entries (CLUT, port 0xF8, entry
; in the high byte) then step through the colours: the whole picture changes.
	.area _HEADER (ABS)
	.org 0x8009
	di
	ld e,#0
loop:	ld a,e
	rrca
	rrca
	rrca
	and #0x07
	out (#0xFE),a
	ld a,e
	and #0x7F
	ld d,a
	ld bc,#0x0FF8		; CLUT entries 15..1 (B), port 0xF8 (C)
clut:	out (c),d
	djnz clut
	out (c),d		; entry 0
	inc e
	ld hl,#3000
delay:	dec hl
	ld a,h
	or l
	jr nz,delay
	jr loop
	.org 0x8100
	.ascii "BOOT"
