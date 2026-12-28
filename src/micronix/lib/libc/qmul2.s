;	Z280 32-bit multiply, low 32 bits.
;
;	Entry: HL':HL = first operand (high:low 16), DE':DE = second.
;	Exit:  HL':HL = product mod 2^32.
;
;	The word multiply MULTUW gives 16x16 -> 32 in DE:HL.  Writing
;	the operands as ah:al and bh:bl, the low 32 bits are
;
;		al*bl + ((al*bh + ah*bl) << 16)   (mod 2^32)
;
;	so three MULTUW instructions are enough; ah*bh is above bit 31
;	and drops out.  The unsigned form is right for the pieces: the
;	low 32 bits do not depend on signedness.
;
;	The operand copies are pushed in the order the three products
;	consume them, so each is a pair of pops and no frame is needed.
;	The high word is accumulated in BC while the multiply clobbers
;	HL/DE; the final swap leaves the low word in the caller's bank
;	and the high word in HL'.  BC is saved and restored.

	psect	text
	global	qmul

qmul:
	push	bc
	push	hl			; al
	push	de			; bl
	exx
	push	hl			; ah
	exx
	push	de			; bl
	push	hl			; al
	exx
	push	de			; bh
	;
	; Stack (top first): bh, al, bl, ah, bl, al, saved bc.
	; Currently the alternate bank is selected; the three products
	; and the accumulator all live there.
	;
	pop	de			; bh
	pop	hl			; al
	multuw	hl,de			; al * bh, low half
	ld	b,h
	ld	c,l			; accumulator = al*bh low

	pop	de			; bl
	pop	hl			; ah
	multuw	hl,de			; ah * bl, low half
	add	hl,bc
	ld	b,h
	ld	c,l			; accumulator += ah*bl low

	pop	de			; bl
	pop	hl			; al
	multuw	hl,de			; al * bl, full 32 bits
	ex	de,hl			; HL = high, DE = low
	add	hl,bc			; high word of result
	push	de			; low word to the caller's bank
	exx
	pop	hl			; HL = low word in caller's bank
	pop	bc			; restore caller BC
	ret
