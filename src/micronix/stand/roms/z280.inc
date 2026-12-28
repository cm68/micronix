;****************************************************************
;*								*
;* Z280 S-100 board geometry shared by the boot stub and the	*
;* monitor image.  The boot EEPROM is mapped at ROMBASE, and	*
;* the CPLD aliases it over every 64K boundary while BOOTED is	*
;* clear (until the first memory write).  See the V2.0 hardware	*
;* notes in hardware/z280-s100.					*
;*								*
;* The monitor image is stored at flash offset 0x1000 and the	*
;* level 1 boot selector at 0x2000.  Their offsets are fixed	*
;* here because the boot stub copies both before the ROM alias	*
;* disappears.							*
;*								*
;****************************************************************

ROMBASE	 equ	0400000h		;flash physical base
ROMPAGE	 equ	ROMBASE >> 12		;flash page number
MONPAGE	 equ	01FFh			;system low page (monitor RAM)
VECPAGE	 equ	01FEh			;interrupt/trap vector table page
L1PAGE	 equ	000Fh			;l1boot RAM page (logical 0f000h)
MONOFFPG equ	ROMPAGE + 1		;monitor image at flash+1000h
L1OFFPG	 equ	ROMPAGE + 2		;l1boot image at flash+2000h
ITVP	 equ	VECPAGE << 4		;ITV register value (page<<4)

;	The monitor's system low page copy is private to system mode.
;	User page 0 is the bus page 0 (physical page 0), and the
;	level 1 boot selector uses system page 1 as its window onto it.
;	Page 0x1FE holds the Z280 trap vector table (mapped at 0d000h
;	during monitor bring-up).

;	Boot device policy when there is no MPZ80 switch register.  The
;	value follows the old negated-switch convention: bits 0x08..0x80
;	enable the five boot classes and 0x04 asks init for multiuser.
;	Zero enters the monitor prompt on reset; the monitor's B command
;	still boots level 1.  Set to 0F8h here to make reset boot.
DEFSW	 equ	000h

;	Monitor stack.  The old MPZ80 monitor used monstk in the low
;	variables; the Z280 console driver and monitor are allowed to
;	use the free tail of the 4K low page.
ZSTK	 equ	07F0h

;	Console driver entry stride and handshake values
CSEND	 equ	0
CRECV	 equ	3
CREDY	 equ	6
