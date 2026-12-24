;
; p1cpm.s - the two machine-level pieces of the pass runtime.
;
; bdos(fn, arg): C=fn, DE=arg, call 5.  A comes back sign-extended,
; which is how open/make report 0FFh failure as -1.  BC is preserved
; because ccc keeps register variables there.
;
	global	csv, cret
	global	_bdos
	global	_brk, _sbrk, _memtop

	.extern	__Hbss

entry	equ	5
arg	equ	6

	psect	text
_bdos:
	; ccc passes the first argument in HL and the second on the
	; stack.  csv (the HiTech frame helper) clobbers HL, so save
	; the function in BC first, and the caller's BC - a ccc
	; register variable - in DE, which is scratch at a call.
	; After csv the second argument is at (ix+6); the BDOS gets
	; C=function and DE=argument.
	ld	d,b
	ld	e,c		; save caller's BC in DE (scratch)
	ld	b,h
	ld	c,l		; function in BC
	call	csv		; csv preserves BC/DE, clobbers HL
	push	de		; caller's BC
	ld	e,(ix+arg)
	ld	d,(ix+arg+1)	; second argument
	push	ix
	push	iy
	call	entry
	pop	iy
	pop	ix
	ld	l,a
	rla
	sbc	a,a
	ld	h,a
	pop	de
	ld	b,d
	ld	c,e		; caller's BC back
	jp	cret
;
; brk/sbrk: the break starts at the end of bss and grows toward the
; stack.  The 576-byte guard is the same one libunix used; CP/M has no
; kernel to refuse a store past the stack.
;
_brk:
	ld	(_memtop),hl
	ld	hl,0
	ret

_sbrk:
	push	bc
	ex	de,hl
	ld	hl,(_memtop)
	ld	a,h
	or	l
	jr	nz,1f
	ld	hl,__Hbss
	ld	(_memtop),hl
1:
	ld	a,d
	or	e
	jr	z,3f
	push	hl
	add	hl,de
	bit	7,d
	jr	nz,2f
	jr	c,4f
	ex	de,hl
	ld	hl,0
	add	hl,sp
	ld	bc,-576
	add	hl,bc
	or	a
	sbc	hl,de
	ex	de,hl
	jr	c,4f
2:
	ld	(_memtop),hl
	pop	hl
	jr	3f
4:
	pop	hl
	ld	hl,-1
3:
	pop	bc
	ret

	.data
_memtop:
	.dw	0

;
; getsp - the malloc guard reads the current stack pointer.
;
	global	_getsp
_getsp:
	ld	hl,0
	add	hl,sp
	ret
