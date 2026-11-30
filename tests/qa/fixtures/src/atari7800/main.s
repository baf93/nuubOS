; nuubOS QA test ROM (Atari 7800, ca65): MARIA draws an empty display list
; (16 zones of 16 lines, no objects), so every line shows the background
; colour; it steps once per frame (VBLANK from MSTAT).
INPTCTRL = $01
BACKGRND = $20
MSTAT    = $28
DPPH     = $2C
DPPL     = $30
CTRL     = $3C

.segment "CODE"
reset:	sei
	cld
	lda #$07
	sta INPTCTRL		; lock the console in 7800 mode
	lda #$7F
	sta CTRL		; DMA off while setting up
	ldx #$FF
	txs
	lda #>dll
	sta DPPH
	lda #<dll
	sta DPPL
vb0:	bit MSTAT
	bpl vb0
	lda #$40
	sta CTRL		; DMA on, normal display
	ldy #0
loop:	bit MSTAT		; wait for VBLANK
	bpl loop
	sty BACKGRND
	iny
wait:	bit MSTAT		; and for its end
	bmi wait
	jmp loop
nmi:
irq:	rti

empty:	.byte 0, 0		; display list: end at once
dll:	.repeat 16
	.byte $0F, >empty, <empty	; 16 lines, that display list
	.endrep

.segment "SIGN"
	.byte $FF, $87		; no signature check region, 7800 cart

.segment "VECTORS"
	.word nmi, reset, irq
