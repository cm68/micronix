;
;	_exit(status) - exit without flushing
;
;	The status reaches CP/M 3 through bdos function 108, the return
;	code the system keeps for whoever ran us.  See exit.s for why
;	that replaced a store to 80H.
;
;	The argument is read off the stack rather than out of hl because
;	this is called as an ordinary C function and never returns.
;
	global	__exit, __cpm_clean

RETCODE	equ	108		;bdos: get/set program return code

	psect	text
__exit:
	call	__cpm_clean
	pop	hl		;return address
	pop	de		;exit status, straight into de for bdos
	;CP/M 3 return code: non-zero status must be in FFxx, but
	;FFFD (BDOS fatal), FFFE (CTRL-C) and FFFF (108 get) are special.
	ld	a,d
	or	e
	jr	z,9f
	ld	d,0ffh
	ld	a,e
	cp	0fdh
	jr	z,8f
	cp	0feh
	jr	z,8f
	cp	0ffh
	jr	z,8f
	jr	7f
8:	ld	de,0ff01h
	jr	7f
9:	ld	de,0
7:
	ld	c,RETCODE
	call	5
	jp	0		;warm boot
