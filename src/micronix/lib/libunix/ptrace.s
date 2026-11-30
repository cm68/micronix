;
; ptrace system call
;
; ptrace(request, pid, addr, data)
;
; request and pid are ints, addr and data are ints carrying either a
; child address or, for GETREGS/SETREGS, a pointer to a struct regs in
; the caller's address space.
;
; returns -1 on error, else the request's value
;
	.extern _errno
	.global _ptrace

	.text
_ptrace:
	ld	(req),hl		; request arrives in hl
	pop	hl			; discard ret address
	pop	hl			; pid
	ld	(pid),hl
	pop	hl			; addr
	ld	(addr),hl
	pop	hl			; data
	ld	(data),hl

	ld	hl,-8			; four pops moved sp by eight
	add	hl,sp
	ld	sp,hl

	rst	08h
	.db	000h
	.dw	scall
	ret	nc
	ld	(_errno),hl
	ld	hl,-1
	ret

	.data
scall:	.db	0cfh
	.db	01ah			; 26 decimal
req:	.dw	0
pid:	.dw	0
addr:	.dw	0
data:	.dw	0

; vim: tabstop=8 shiftwidth=8 noexpandtab:
