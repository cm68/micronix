;	Z280 16-bit divide and modulus.
;
;	Entry: HL = dividend, DE = divisor.
;	Exit:  HL = quotient, DE = remainder.
;	adiv/amod signed, ldiv/lmod unsigned.
;
;	The Z280 word divide takes a 32-bit dividend in DE:HL and a
;	16-bit divisor, giving the quotient in HL and remainder in DE.
;	For unsigned, DE is cleared and DIVUW does the 16/16 division.
;	For signed, EXTS HL sign-extends the dividend into DE and DIVW
;	does it directly, remainder sign and all.
;
;	The instruction traps on a zero divisor and on quotient overflow,
;	where the old shift-and-subtract helpers did not.  A zero divisor
;	is caught first, and so is the one signed overflow, -32768 / -1,
;	which the old helper answered -32768 with remainder 0.  Those are
;	C's undefined cases, but keeping them away from the trap costs a
;	few bytes and leaves the helper's observable behaviour unchanged.

	psect	text
	global	adiv,ldiv,amod,lmod

amod:
	call	adiv
	ex	de,hl
	ret

lmod:
	call	ldiv
	ex	de,hl
	ret

ldiv:
	ld	a,d
	or	e
	jr	nz,ldivgo
	ld	d,h			; /0: quotient 0, remainder dividend
	ld	e,l
	ld	hl,0
	ret
ldivgo:
	push	bc
	ld	b,d
	ld	c,e			; divisor in BC for DIVUW
	ld	de,0			; 32-bit dividend = 0:HL
	divuw	dehl,bc
	pop	bc
	ret

adiv:
	ld	a,d
	or	e
	jr	nz,adivchk
	ld	d,h			; /0 as ldiv
	ld	e,l
	ld	hl,0
	ret
adivchk:
	ld	a,h
	cp	80h			; -32768 / -1 would overflow the
	jr	nz,adivgo		; signed byte quotient and trap
	ld	a,l
	or	a
	jr	nz,adivgo
	ld	a,d
	and	e
	inc	a
	jr	nz,adivgo
	ld	de,0			; old answer: -32768, remainder 0
	ret
adivgo:
	push	bc
	ld	b,d
	ld	c,e			; divisor in BC for DIVW
	exts	hl			; sign-extend HL into DE:HL
	divw	dehl,bc
	pop	bc
	ret
