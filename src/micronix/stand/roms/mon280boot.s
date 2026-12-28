;****************************************************************
;*								*
;* Z280 S-100 boot stub.  This is the first flash page, copied to	*
;* logical 0 at reset while BOOTED is clear.  It installs the	*
;* initial system MMU map, copies the 4K monitor image and the	*
;* 4K level 1 boot selector out of the boot EEPROM into local	*
;* RAM, then remaps page 0 onto the monitor page and enters the	*
;* monitor at 0800h.						*
;*								*
;* The first memory write (the monitor copy's LDIR) clears	*
;* BOOTED in the control CPLD.  All flash source pages are also	*
;* mapped where the flash really is, so reads stay valid after	*
;* the alias disappears.						*
;*								*
;****************************************************************

	.z80
	aseg
	org	0
	.include "z280.inc"

start:
	; I/O page FF: on-chip MMU control registers
	ld	hl,00ffh
	ld	c,08h
	.db	0edh,06eh		; ldctl (c),hl

	; System PDR pointer = 0x10 (PDR 0), then write 16 descriptors
	; with the block-move port (word, auto-increment).
	ld	a,10h
	out	(0f1h),a
	ld	hl,bootpdrs
	ld	bc,10f4h
	.db	0edh,093h		; otirw

	; Enable translation, flat 4K pages (STE only).
	ld	hl,0800h
	ld	bc,00f0h
	.db	0edh,0bfh		; outw (c),hl

	; Copy the monitor image: flash+1000h (logical c000h) to the
	; low page at logical 1000h.  The first write clears BOOTED.
	ld	hl,0c000h
	ld	de,1000h
	ld	bc,1000h
	ldir

	; Copy level 1 boot: flash+2000h (logical d000h) to physical
	; page 0f000h (logical f000h).
	ld	hl,0d000h
	ld	de,0f000h
	ld	bc,1000h
	ldir

	; Continue in page 14, still mapped to flash offset 0, before
	; changing page 0 out from under the instruction stream.
	jp	cont + 0e000h

cont:
	; Select system PDR 0 and point it at the monitor low page.
	ld	a,10h
	out	(0f1h),a
	ld	hl,(MONPAGE << 4) | 0ah
	ld	bc,00f5h
	.db	0edh,0bfh		; outw (c),hl
	nop
	nop
	jp	0800h			; monitor entry (getsw)

; ---- initial system descriptors ------------------------------------
;	V=08h, C=02h, WP=04h, M=01h; cacheable valid = 0ah.

bootpdrs:
	dw	(ROMPAGE   << 4) | 0ah	; PDR 0  flash offset 0 (boot stub)
	dw	(MONPAGE   << 4) | 0ah	; PDR 1  monitor low page
	dw	(002h      << 4) | 0ah	; PDR 2  identity
	dw	(003h      << 4) | 0ah
	dw	(004h      << 4) | 0ah
	dw	(005h      << 4) | 0ah
	dw	(006h      << 4) | 0ah
	dw	(007h      << 4) | 0ah
	dw	(008h      << 4) | 0ah
	dw	(009h      << 4) | 0ah
	dw	(00ah      << 4) | 0ah
	dw	(00bh      << 4) | 0ah
	dw	(MONOFFPG  << 4) | 0ah	; PDR 12 monitor image source
	dw	(L1OFFPG   << 4) | 0ah	; PDR 13 l1boot image source
	dw	(ROMPAGE   << 4) | 0ah	; PDR 14 boot-stub continuation
	dw	(L1PAGE    << 4) | 0ah	; PDR 15 l1boot RAM destination

	end
