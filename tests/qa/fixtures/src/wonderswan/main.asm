; nuubOS QA test ROM (WonderSwan, NASM): no layer on, the background shade
; steps once per frame (line counter, port 0x02, reaches 144 at VBLANK).
; Placed at F000:0000 (offset 0x10000 of the 128 KB ROM); mkrom.py adds the
; reset jump and header at the end.
bits 16
org 0
start:	cli
	cld
	xor ax, ax
	mov ss, ax
	mov ds, ax
	mov sp, 0x2000
	mov al, 1
	out 0x14, al		; LCD on
	xor al, al
	out 0x00, al		; no layers: the background colour fills the screen
	out 0x01, al		; background = palette 0, colour 0
	xor bx, bx
frame:	in al, 0x02
	cmp al, 144
	jne frame
	mov al, bl
	shr al, 2
	and al, 0x07
	out 0x1C, al		; shade of colour 0
	inc bx
vbl:	in al, 0x02
	cmp al, 144
	je vbl
	jmp frame
