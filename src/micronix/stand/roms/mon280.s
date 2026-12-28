;****************************************************************
;*								*
;* Z280 monitor build wrapper.  The monitor source is shared with	*
;* the MPZ80 roms in mon500.s; defining Z280 selects the Z280	*
;* hardware layer (MMU, on-chip UART, boot entry and traps), while	*
;* the interactive monitor command set stays one source.		*
;*								*
;****************************************************************

Z280	=	1
	.include "mon500.s"
