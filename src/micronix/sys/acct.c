/*
 * CPU-time accounting helper
 *
 * sys/acct.c
 *
 * The addition in wait() that folds a reaped child's own and children's
 * times into the parent's children totals.  It is a 32-bit add of three
 * longs, twice, and the q* runtime is a poor fit for it: qld loads into
 * HL'HL, so adding two of those means pushing the first long and
 * shuffling it into DE'DE before qadd can run.  The loop here adds the
 * two child longs first, then the parent's, in 16-bit halves; the carry
 * into the high word is the carry out of the second low-word add, so it
 * is never more than one and adc is enough.
 *
 * This is 16 bytes larger than the compact q* loop, but roughly twice
 * as fast per call; the direct form is the one kept.
 *
 * The displacements are struct proc's: utime is at 106 and cutime at
 * 114, and the two fields the loop walks are four bytes apart.  The
 * helper is only compiled with PROC_ACCT; without it this file is an
 * empty object.
 *
 * vim: tabstop=4 shiftwidth=4 noexpandtab:
 */
#include <types.h>
#include <sys/sys.h>
#include <sys/proc.h>

#ifdef PROC_ACCT
/*
 * acct_child(child)
 *
 * Entry: HL = child.  u.p is the parent.  Preserves BC, IX and IY; DE
 * and HL are scratch, as they are across a call.
 */
void
acct_child(child)
    struct proc *child;
{
    asm {
	push	ix
	push	iy
	push	hl
	pop	iy
	ld	ix,(_u+33)
	ld	de,106
	add	ix,de
	add	iy,de
	push	bc
	ld	b,2
acct_loop:
	ld	l,(iy+2)
	ld	h,(iy+3)
	ld	e,(iy+10)
	ld	d,(iy+11)
	add	hl,de
	push	hl
	ld	l,(iy+0)
	ld	h,(iy+1)
	ld	e,(iy+8)
	ld	d,(iy+9)
	adc	hl,de
	pop	de
	push	hl
	ld	l,(ix+10)
	ld	h,(ix+11)
	add	hl,de
	ld	(ix+10),l
	ld	(ix+11),h
	pop	hl
	ld	e,(ix+8)
	ld	d,(ix+9)
	adc	hl,de
	ld	(ix+8),l
	ld	(ix+9),h
	ld	de,4
	add	ix,de
	add	iy,de
	djnz	acct_loop
	pop	bc
	pop	iy
	pop	ix
    }
}
#endif
