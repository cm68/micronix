; Z280 compiler runtime helpers: SP-relative frames and enter/exit stubs.
;
; The frame layout is the Z80 one with the saved IY word removed:
; at the body SP points at the caller's return address, then the
; spilled first argument (two bytes for a byte or word, four for a
; long), then the caller's other arguments.  Locals are SP-relative
; with a 16-bit SR displacement.
;
; Entry helpers spill the first argument (A for a byte, HL for a word,
; HL':HL for a long) into a fresh slot above the return address, build
; the scalar area, save BC/IX when this variant says so, and jump to
; the body.  The parseast code pushes IY inline if it is a register
; variable, then allocates the rest of the frame.
;
; Exit helpers unwind the frame, move the caller's return address over
; the spilled first-argument slot, and return.  The word after the call
; is the frame size to unwind.

	global	csv,cret,indir,ncsv
	psect	text
csv:	pop	hl
	push	iy
	push	ix
	ld	ix,0
	add	ix,sp
	jp	(hl)
cret:	ld	sp,ix
	pop	ix
	pop	iy
	ret
indir:	jp	(hl)

; ---------------------------------------------------------------
; Plain entries (no scalar area, no saved BC/IX; no .dw)

	global	fenter,fenterb,fenterw,fenterq

fenterb:
	ld	l,a
fenterw:
	pop	de		; the body address
	pop	af		; the caller's return address
	push	hl		; spill arg 1 into its slot
	push	af		; return address
	push	de		; body address
	ret
fenterq:
	pop	de
	pop	af
	push	hl		; low word, at the higher address
	exx
	push	hl		; high word, at the lower
	exx
	push	af
	push	de
	ret
fenter:
	pop	hl
	jp	(hl)

; ---------------------------------------------------------------
; Entries with a scalar-area word (.dw -savebase after the call)

	global	fentn,fentb,fentx,fentbx
	global	fentnw,fentbw,fentxw,fentbxw
	global	fentnb,fentbb,fentxb,fentbxb
	global	fentnq,fentbq,fentxq,fentbxq

; no parameters: no first argument to spill

fentn:
	pop	de		; -> .dw word
	ld	a,(de)
	inc	de
	ld	l,a
	ld	a,(de)
	inc	de
	ld	h,a		; hl = -savebase, de = body
	add	hl,sp
	ld	sp,hl
	push	de
	ret

fentb:
	pop	de
	ld	a,(de)
	inc	de
	ld	l,a
	ld	a,(de)
	inc	de
	ld	h,a
	add	hl,sp
	ld	sp,hl
	push	bc
	push	de
	ret

fentx:
	pop	de
	ld	a,(de)
	inc	de
	ld	l,a
	ld	a,(de)
	inc	de
	ld	h,a
	add	hl,sp
	ld	sp,hl
	push	ix
	push	de
	ret

fentbx:
	pop	de
	ld	a,(de)
	inc	de
	ld	l,a
	ld	a,(de)
	inc	de
	ld	h,a
	add	hl,sp
	ld	sp,hl
	push	bc
	push	ix
	push	de
	ret

; word/byte first argument

fentnb:
	ld	l,a
fentnw:
	pop	de		; -> .dw word
	pop	af		; caller return
	push	hl		; arg 1
	push	af		; caller return again (body R)
	ld	a,(de)
	inc	de
	ld	l,a
	ld	a,(de)
	inc	de
	ld	h,a		; hl = -savebase, de = body
	add	hl,sp
	ld	sp,hl
	push	de
	ret

fentbb:
	ld	l,a
fentbw:
	pop	de
	pop	af
	push	hl
	push	af
	ld	a,(de)
	inc	de
	ld	l,a
	ld	a,(de)
	inc	de
	ld	h,a
	add	hl,sp
	ld	sp,hl
	push	bc
	push	de
	ret

fentxb:
	ld	l,a
fentxw:
	pop	de
	pop	af
	push	hl
	push	af
	ld	a,(de)
	inc	de
	ld	l,a
	ld	a,(de)
	inc	de
	ld	h,a
	add	hl,sp
	ld	sp,hl
	push	ix
	push	de
	ret

fentbxb:
	ld	l,a
fentbxw:
	pop	de
	pop	af
	push	hl
	push	af
	ld	a,(de)
	inc	de
	ld	l,a
	ld	a,(de)
	inc	de
	ld	h,a
	add	hl,sp
	ld	sp,hl
	push	bc
	push	ix
	push	de
	ret

; long first argument: spill both halves, then build the frame

fentnq:
	pop	de
	pop	af
	push	hl
	exx
	push	hl
	exx
	push	af
	ld	a,(de)
	inc	de
	ld	l,a
	ld	a,(de)
	inc	de
	ld	h,a
	add	hl,sp
	ld	sp,hl
	push	de
	ret

fentbq:
	pop	de
	pop	af
	push	hl
	exx
	push	hl
	exx
	push	af
	ld	a,(de)
	inc	de
	ld	l,a
	ld	a,(de)
	inc	de
	ld	h,a
	add	hl,sp
	ld	sp,hl
	push	bc
	push	de
	ret

fentxq:
	pop	de
	pop	af
	push	hl
	exx
	push	hl
	exx
	push	af
	ld	a,(de)
	inc	de
	ld	l,a
	ld	a,(de)
	inc	de
	ld	h,a
	add	hl,sp
	ld	sp,hl
	push	ix
	push	de
	ret

fentbxq:
	pop	de
	pop	af
	push	hl
	exx
	push	hl
	exx
	push	af
	ld	a,(de)
	inc	de
	ld	l,a
	ld	a,(de)
	inc	de
	ld	h,a
	add	hl,sp
	ld	sp,hl
	push	bc
	push	ix
	push	de
	ret

; ---------------------------------------------------------------
; Exit helpers: unwind and move the return address over the spilled
; first-argument slot.
;
; Called as: call fexit[w|q]
;            .dw <frame unwind bytes>
; The frame unwind word brings SP to the caller's return address slot
; R.  For a function with a first argument, that return address is at
; R and the argument slot is at R+2 (or R+4 for long); the helper
; copies the return address into the slot and returns through it so
; the caller finds only the arguments it pushed.

	global	fexit,fexitw,fexitq

fexit:
	ex	(sp),hl
	ld	e,(hl)
	inc	hl
	ld	d,(hl)
	pop	hl
	ex	de,hl
	add	hl,sp
	ld	sp,hl
	ex	de,hl
	ret

fexitw:
	ex	(sp),hl
	ld	e,(hl)
	inc	hl
	ld	d,(hl)
	pop	hl
	ex	de,hl
	add	hl,sp
	ld	sp,hl
	ld	hl,(sp+0)
	ld	(sp+2),hl
	inc	sp
	inc	sp
	ex	de,hl
	ret

fexitq:
	ex	(sp),hl
	ld	e,(hl)
	inc	hl
	ld	d,(hl)
	pop	hl
	ex	de,hl
	add	hl,sp
	ld	sp,hl
	ld	hl,(sp+0)
	ld	(sp+4),hl
	ld	hl,4
	add	hl,sp
	ld	sp,hl
	ex	de,hl
	ret

; New csv helper used by hand-written code (HiTech frame).

ncsv:
	pop	hl
	push	iy
	push	ix
	ld	ix,0
	add	ix,sp
	ld	e,(hl)
	inc	hl
	ld	d,(hl)
	inc	hl
	ex	de,hl
	add	hl,sp
	ld	sp,hl
	ex	de,hl
	jp	(hl)

; vim: tabstop=4 shiftwidth=4 noexpandtab:
