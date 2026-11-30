;
; ------- A-NATURAL SOURCE: declarations -------
; Decision firmware references
; sys/uhdr.s
; Changed: <2026-08-17 20:01:38 curt>
;
; _trapstack := &8
; _cmask	:= &7
; _ctask	:= &6
; _mask	:= &0x403
; _oldstack := &0x1e0
; _rst1	:= &8
; _trapad := &0x400
; _status := &0x403
; _wtask	:= &0x81b
; _map0	:= &0x600
; _image0 := &0x200
;
; /ram configuration
;
; _usrtop := &0xffff
; _memtop := &0xffff
;
; /Making these references public AFTER their definitions
; /seems to appease A-Natural
;
; public	_trapstack
; public	_oldstack
; public	_cmask
; public	_ctask
; public	_mask
; public	_rst1
; public	_trapad
; public	_status
; public	_wtask
; public	_usrtop
; public	_memtop
; public	_trapvec
; public	_hlt
; public	_xinit
; public	_map0
; public	_image0
;
; /Power-up entry _point
; /Decision firmware expects this to be at 0x1000
;
; 	jump	:= 0303
; 	jump
;
_trapstack=8
_cmask=7
_ctask=6
_mask=0x403
_oldstack=0x1E0
_rst1=8
_trapad=0x400
_status=0x403
_wtask=0x81B
_map0=0x600
_lowbss=0x260
_nsegs=0x260
_lastseg=0x262
_taskmap=0x264
_curmem=0x266
_mlist=0x268
; _segmap follows _mlist: NMOUNT (sys/sys.h) entries of 13 bytes
_segmap=0x2ea
;
; The published counts, in the tail of the freed low memory: segmap's 256
; bytes end at 0x3e9.  main() sets nmtab to NMOUNT, expand_bufs() sets
; nbufs to the header count, and main() sets procstride to
; sizeof(struct proc), so kstat, ps and init - reading /dev/mem - report
; this kernel's sizes without being built with them.  Same convention as
; the process-table and mount-table pointers at 0x1003 and 0x1005.
;
_nmtab=0x3ea
_nbufs=0x3eb
_procstride=0x3ec
_usrtop=0xFFFF
_memtop=0xFFFF
	.globl	_trapstack, _oldstack, _cmask, _ctask, _mask, _rst1
	.globl	_trapad, _status, _wtask, _usrtop, _memtop, _trapvec
	.globl	_hlt, _xinit, _map0, _lowbss, _nsegs, _lastseg, _taskmap, _curmem, _mlist, _segmap
	.globl	_nmtab, _nbufs, _procstride
	.extern	_plist, _start

;
; this is the kernel program entry point, and it expects to be at 0x1000
;

	.defb	0xC3		; jump opcode

; ------- A-NATURAL SOURCE: _trapvec -------
; _trapvec:
; 	&boot
;
; /Hook for ps (at address 0x1003)
; 	&_plist
;
_trapvec:
	.defw	boot

;
; this is the address of the process list so ps can find it.
;
	.defw	_plist

;
; this is the address of the mount table so df can find it.
;
	.defw	_mlist

;
; this is the u structure's offset in a process's u page, for ps.
; The page holds the leaf code, then ustack, then u at a link-time
; offset; without this ps would read the leaf code and report the same
; "PC" for every process.
;
	.defw	_u

;
; boot lands here
;

; ------- A-NATURAL SOURCE: boot -------
; boot:
; 	sp = &0x1000
; 	jmp _start
;
; HL arrives holding the inode the loader booted this kernel from - the
; loader's last act is to put it there, see stand/boot/sexit.s.  The
; kernel wants it because its overlays ride in its own file: it opens
; itself with iget(_rootdev, _kino) rather than by name.  Zero means the
; loader did not say, which is not the same as inode zero, there being no
; inode zero - see _kino below.
;
boot:
	ld	sp,0x1000	; an initial stack pointer at an odd place
	ld	(_kino),hl	; what the loader booted us from
	jp	_start		; enter the kernel

; ------- A-NATURAL SOURCE: _hlt -------
; /Halt intruction for use in _trapc
; _hlt:
; 	hlt
; 	ret
;
_hlt:
	halt
	ret

;
; task0 is entered by the firmware with its return address on the
; firmware stack; task0_body()'s setframe() moves SP to the kernel
; stack.  Park the firmware SP in BC (callee-saved) and hand it back
; in _retask so the ret lands in the firmware, not in u.stack.
;
	.globl	_task0, _retask
	.extern	_task0_body
_task0:
	ld	hl,0
	add	hl,sp		; hl = firmware SP
	ld	b,h
	ld	c,l		; bc = firmware SP
	call	_task0_body	; never returns - ends in retask()
	ret			; not reached

_retask:
	ld	h,b
	ld	l,c		; hl = firmware SP
	ld	sp,hl
	ret

;
; this is the initial program that gets copied out to process 1
; it simply executes /etc/init
;

; ------- A-NATURAL SOURCE: _xinit -------
; /System call to execute "init".
; /Called from start() in _trapc
; 	EXEC	:= 11
; 	SYS	:= rst1
;
; _xinit:
; 	/
; 	SYS; EXEC; &name1; &iargs;
; 	ret		/error return
; 	/
;
_xinit::
	rst	8		; SYS := rst1  (RST 1 -> vector 0x08)
	.defb	11		; EXEC := 11  (syscall number)
	.defw	initprog
	.defw	iargs
	ret

; ------- A-NATURAL SOURCE: name1 -------
; name1:
; 	/
; 	"/etc/init\0";
; 	/
;
initprog:
	.defb	"/etc/init", 0

; ------- A-NATURAL SOURCE: iargs -------
; iargs:
; 	/
; 	&iarg0;
; 	&0;
; 	/
;
iargs:
	.defw	0		; empty argv, as the reference kernel passes

;
; dicount - the interrupt-disable nesting counter for _di/_ei/_enable/
; _disable in sub8.s.  It is mutable, so it cannot live in the cloned
; u page, and it must sit below blist so the buffer headers' expansion
; never overwrites it.  uhdr.o links first, so defining it here puts it
; at the very front of the data segment.
;
	.data
	.globl	dicount
dicount:
	.defb	0

;
; _kino - the inode the loader booted this kernel from, stashed by boot:
; above before _start could clobber HL.  It is mutable, so it cannot live
; in the cloned u page, and it sits here for dicount's reason: uhdr.o
; links first, so this is the front of the data segment and below blist.
;
; Zero means the loader did not say - a boot path that does not go through
; stand/boot, or one that failed to pick a file.  It is not a valid inode:
; inodes are numbered from one, the root being the first.
;
	.globl	_kino
_kino:
	.defw	0
