; Wrappers from ccc's long calling convention to float.s's.
;
; ccc passes the first long argument in HL (low) and HL' (high), and
; any further long arguments on the stack as
;     [ret][high b][low b]
; The caller pops those stack arguments after the call, so they must
; still be there on return.  A long result comes back in HL (low) and
; HL' (high).  BC and IX are the caller's register variables and are
; preserved; the core uses BC freely, so fconv restores it.
;
; float.s wants the first operand in HLDE (HL = high, DE = low), the
; second under a return address as
;     [ret][low b][high b]
; and answers in HLDE.  Each wrapper parks a, builds the core's frame
; with a private copy of b and fconv as its return, and jumps.  The
; core's own stack is consumed; under it fconv finds the caller's b,
; its return address and its BC, converts HLDE (high:low) to HL':HL
; (low:high), restores BC, and returns to the C caller.

	psect	text
	global	_fadd, _fsub, _fmul, _fdiv, _fneg
	global	fconv
	global	fladd, flsub, flmul, fldiv

_fadd:
	push	bc		; save the caller's BC
	exx			; main HL = high a
	push	hl
	exx			; main HL = low a
	push	hl
	pop	de		; DE = low a
	pop	hl		; HL = high a
	exx			; park a in the alternate bank
	pop	bc		; the caller's BC back from the stack
	pop	de		; the caller's return address
	pop	hl		; high b
	pop	af		; low b
	push	af		; the caller's low b, left for it
	push	hl		; the caller's high b
	push	de		; the caller's return address
	push	bc		; the caller's BC, for fconv
	push	hl		; the core's high b
	push	af		; the core's low b
	ld	hl,fconv
	push	hl		; the core returns here
	exx			; a back in HLDE
	jp	fladd

_fsub:
	push	bc
	exx
	push	hl
	exx
	push	hl
	pop	de
	pop	hl
	exx
	pop	bc
	pop	de
	pop	hl
	pop	af
	push	af
	push	hl
	push	de
	push	bc
	push	hl
	push	af
	ld	hl,fconv
	push	hl
	exx
	jp	flsub

_fmul:
	push	bc
	exx
	push	hl
	exx
	push	hl
	pop	de
	pop	hl
	exx
	pop	bc
	pop	de
	pop	hl
	pop	af
	push	af
	push	hl
	push	de
	push	bc
	push	hl
	push	af
	ld	hl,fconv
	push	hl
	exx
	jp	flmul

_fdiv:
	push	bc
	exx
	push	hl
	exx
	push	hl
	pop	de
	pop	hl
	exx
	pop	bc
	pop	de
	pop	hl
	pop	af
	push	af
	push	hl
	push	de
	push	bc
	push	hl
	push	af
	ld	hl,fconv
	push	hl
	exx
	jp	fldiv

; Entry: the stack is [caller BC][ret][high b][low b] and HLDE is the
; core's high:low answer.  Restore BC, turn the answer into HL':HL,
; and return to the C caller with the stack arguments intact.
fconv:
	pop	bc		; the caller's register variable
	push	hl		; high
	ex	de,hl		; HL = low, DE = high
	exx
	pop	hl		; alternate HL = high
	exx
	ret

; fneg(a): flip the sign bit, leave the mantissa and exponent alone.
_fneg:
	pop	de		; the caller's return address
	push	de		; keep it
	push	bc		; save the caller's BC
	exx			; main HL = high a, alternate = low a
	ld	a,h
	xor	80h
	ld	h,a
	exx			; low back in HL, high (flipped) in HL'
	pop	bc		; restore BC
	pop	de		; return address again
	push	de
	ret

; vim: set tabstop=4 shiftwidth=4 noexpandtab:
