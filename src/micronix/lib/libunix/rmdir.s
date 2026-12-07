;
; rmdir system call
;
; rmdir(name)
; char *name;
;
; Removes an empty directory.  The parent entry and the directory's
; own ".." link go in the same call.  The parent must be writable and
; the caller must own the directory (or be the super-user).  The
; directory must not be the current directory or the root, and must
; have no entries other than "." and "..".
;
; returns 0 on success, -1 on failure
;
	.extern _errno
	.global _rmdir

	.text
_rmdir:
	ld 	(name),hl		; the argument arrives in hl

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
	.db 	032h
name:	.dw 	0

; vim: tabstop=8 shiftwidth=8 noexpandtab:
