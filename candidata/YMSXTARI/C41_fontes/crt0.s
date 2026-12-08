; crt0 minimo para MSX-DOS (.COM em 0100h)
	.module crt0
	.globl _main
	.globl l__INITIALIZER
	.globl s__INITIALIZED
	.globl s__INITIALIZER
	.globl _ymsx_end
	.area _HEADER (ABS)
	.org 0x0100
	call gsinit
	call _main
	jp 0                  ; volta ao DOS (warm boot)
	.area _HOME
	.area _CODE
	.area _INITIALIZER
	.area _GSINIT
	.area _GSFINAL
	.area _TAIL
	.area _DATA
	.area _INITIALIZED
	.area _BSEG
	.area _BSS
	.area _HEAP
	.area _GSINIT
gsinit::
	ld bc, #l__INITIALIZER
	ld a, b
	or a, c
	jr Z, gsinit_next
	ld de, #s__INITIALIZED
	ld hl, #s__INITIALIZER
	ldir
gsinit_next:
	.area _GSFINAL
	ret
	.area _TAIL
_ymsx_end::
