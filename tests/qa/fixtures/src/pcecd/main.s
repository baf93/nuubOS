; nuubOS QA test ROM (PC Engine CD, ca65 --cpu huc6280): runs inside the IPL
; sector. The System Card loads the data track's first two sectors at
; $2800-$37FF, checks the ID string at $3020 and, with IPLBLN = 0, jumps to
; $3000 + IPLJMP = $3090 (mkrom.py writes the IPL information block). The
; VCE background colours (0 and $100) then step through the palette.
VCE_ADDR_LO = $0402
VCE_ADDR_HI = $0403
VCE_DATA_LO = $0404
VCE_DATA_HI = $0405

.segment "CODE"
	sei
	csh			; 7.16 MHz
	ldx #0
loop:	stz VCE_ADDR_LO		; colour 0 (background)
	stz VCE_ADDR_HI
	stx VCE_DATA_LO
	stz VCE_DATA_HI
	stz VCE_ADDR_LO		; colour $100 (sprites' 0: shown with the display off)
	lda #1
	sta VCE_ADDR_HI
	stx VCE_DATA_LO
	stz VCE_DATA_HI
	inx
	ldy #$30
d1:	lda #$FF
d2:	dec a
	bne d2
	dey
	bne d1
	bra loop
