;	Floating multiplication, Z280 edition.
;
;	Both mantissas are 24 bits, in L (high byte) and DE (low word).
;	Writing one as ah:al and the other as bh:bl (ah,bh 8 bits and
;	al,bl 16 bits), the low 31 bits of the product divided by 2^17 are
;
;		P = ah*bh*2^15 + ((ah*bl + bh*al + high16(al*bl)) >> 1)
;
;	which is exactly what the Z80 shift-and-add loop computed.  Each
;	16x8 term is one MULTUW, with the byte operand zero-extended; the
;	8x8 term is one more.  The products are summed in BC (low word)
;	and IX (high word), which MULTUW leaves alone.
;
;	The operands are pushed in the order the four products consume
;	them, so no frame or memory temporaries are needed.  The first
;	product initializes the accumulator instead of being added to it.

	psect	text
	global	flmul

flmul:
	call	fsetup
	push	bc			; left and right exponents/signs
	push	ix			; save the caller's register variable

	; Stack the seven operand copies bottom-to-top for the products,
	; in order T1, LL, T2, HH: aH, bH, bH, aL, aL, bL, bL.
	; The main bank's HL stays aH for the first product.
	ld	h,0			; main HL = aH
	push	hl			; aH
	exx
	ld	h,0			; alternate HL = bH
	push	hl			; bH for HH
	push	hl			; bH for T2
	exx
	push	de			; aL for LL
	push	de			; aL for T2
	exx
	push	de			; bL for LL
	push	de			; bL for T1
	exx

	; T1 = aH * bL, and initialize the accumulator from it.
	pop	de
	multuw	hl,de
	ld	b,h
	ld	c,l			; low word of U
	push	de
	pop	ix			; high word of U

	; LL = aL * bL; only its high word is wanted.
	pop	de
	pop	hl
	multuw	hl,de
	ex	de,hl			; HL = high16(aL*bL)
	add	hl,bc
	ld	b,h
	ld	c,l
	jr	nc,1f
	inc	ix
1:

	; T2 = bH * aL.
	pop	de
	pop	hl
	multuw	hl,de
	add	hl,bc
	ld	b,h
	ld	c,l
	jr	nc,2f
	inc	de
2:
	add	ix,de

	; HH = aH * bH.
	pop	de
	pop	hl
	multuw	hl,de

	; W = (HH << 16) + U; P = W >> 1.
	addw	hl,ix			; HL = HH + high16(U)
	srl	h
	rr	l
	rr	b
	rr	c
	ld	d,b
	ld	e,c
	pop	ix			; restore the caller's IX

	; P is in HL:DE.  Normalized inputs make P 29 or 30 bits, so
	; the shift is six or seven places and the guard bit is the last
	; bit shifted out of E.
	ld	b,6
	ld	c,b
	bit	6,h
	jr	z,3f
	inc	b
	inc	c
3:
	srl	h
	rr	l
	rr	d
	rr	e
	djnz	3b
	ex	af,af'			; keep the guard carry
	ld	h,c			; H = shift count for exponent
	pop	bc			; restore the exponents/signs
	bit	7,l
	jp	z,fpzero
	ld	a,c
	res	7,a
	sub	47h			; bias 65 plus the six shifts
	add	a,h
	ld	h,b
	res	7,h
	add	a,h
	jp	m,fpovrflw
	ld	h,a
	ld	a,c
	xor	b
	ret	p
	set	7,h
	ex	af,af'
	ret	nc
	jp	round
