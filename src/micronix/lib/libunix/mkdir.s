;
; mkdir system call
;
; mkdir(name, mode)
; char *name;
; int mode;
;
; Creates a directory.  The "." and ".." entries are made by the
; kernel as part of this call, so a signal cannot land between them.
; The parent directory must be writable.  Unlike mknod, this call is
; not restricted to the super-user.
;
; returns 0 on success, -1 on failure
;
	.extern _errno
	.global _mkdir

	.text
_mkdir:
	ld 	(name),hl		; the first argument arrives in hl
	pop 	hl			; discard ret addr
	pop 	hl			; second argument
	ld 	(mode),hl

	ld 	hl,-4			; restore stack
	add 	hl,sp
	ld 	sp,hl

	rst 	08h
	.db 	000h
	.dw 	scall
	ex 	de,hl
	ld 	hl,0
	ret 	nc
	ld 	(_errno),de
	dec 	hl
	ret

	.data
scall:	.db 	0cfh
	.db 	031h
name:	.dw 	0
mode:	.dw 	0

; vim: tabstop=8 shiftwidth=8 noexpandtab:
