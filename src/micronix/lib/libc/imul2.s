;	Z280 16-bit multiply.
;
;	amul/lmul take the left operand in HL and the right in DE, and
;	return the low 16 bits of the product in HL.  MULTW does the
;	whole 16x16 product into DE:HL in one instruction; the low half
;	is the same signed or unsigned, so one form covers both.
;	BC is untouched, as amul promises.

	psect	text
	global	amul,lmul

amul:
lmul:
	multw	hl,de
	ret
