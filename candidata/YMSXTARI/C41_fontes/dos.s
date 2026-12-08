; dos.s - chamada generica ao BDOS do MSX-DOS 2 / Nextor com B, DE, HL e A (para _RDDRV 73h, _GETCD 59h ...).
; Interface C sem parametros em registrador: dos_fn (funcao), dos_a, dos_b, dos_de, dos_hl entram; dos_a = A na saida.
	.module dos
	.globl _dos_fn
	.globl _dos_a
	.globl _dos_b
	.globl _dos_de
	.globl _dos_hl
	.globl _dos_ix
	.globl _dos_call

	.area _CODE

_dos_call::
	push	ix
	push	iy
	ld	ix,(_dos_ix)
	ld	hl,(_dos_hl)
	ld	de,(_dos_de)
	ld	a,(_dos_b)
	ld	b,a
	ld	a,(_dos_fn)
	ld	c,a
	ld	a,(_dos_a)
	call	5
	ld	(_dos_a),a
	pop	iy
	pop	ix
	ret

; overlay do BROWSE (area _OVL, ligada em C000h): o .COM guarda a imagem na pagina 2 (8000h); ovl_unpack a copia para C000h
	.globl s__OVL
	.globl l__OVL
	.globl _ovl_store
	.globl _ovl_unpack
	.globl _ovl_base
	.globl _ovl_len
_ovl_unpack::
	ld	bc,#l__OVL
	ld	a,b
	or	a,c
	ret	Z
	ld	hl,#_ovl_store		; armazem do overlay no .COM (-Wl-g_ovl_store=...)
	ld	de,#s__OVL
	ldir
	ret
_ovl_base::	.dw	s__OVL
_ovl_len::	.dw	l__OVL

	.area _DATA
_dos_fn::	.ds	1
_dos_a::	.ds	1
_dos_b::	.ds	1
_dos_de::	.ds	2
_dos_hl::	.ds	2
_dos_ix::	.ds	2
