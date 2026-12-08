; mapper.s - memoria mapeada do MSX-DOS 2 para o YMPLAY (V2.0)
; Portado de C:\FTP\UFTP\SRC\MAPPER.MAC (testado no UFTP). Interface C SEM parametros em registrador:
; os argumentos passam por variaveis globais, para nao depender da convencao de chamada do SDCC.
;
;   u8   mp_init(void)   1 = rotinas de mapper do MSX-DOS 2 achadas; preenche mp_tot e mp_free
;   u8   mp_alloc(void)  reserva um segmento de 16 KB; devolve o numero; mp_err = 1 se nao ha
;   void mp_free(u8 s)   devolve o segmento (unico parametro, em A)
;   u8   mp_get2(void)   segmento hoje na pagina 2 (para conferir que e restaurado)
;   void mp_rd(void)     segmento mp_seg, deslocamento mp_off, mp_n bytes (<=256) -> mp_buf
;   void mp_wr(void)     mp_buf -> segmento mp_seg, deslocamento mp_off, mp_n bytes (<=256)
; Condicao: mp_off + mp_n <= 4000h. A pagina 2 (8000h-BFFFh) so e usada como janela, com DI.
; FORA da pagina 2 (8000h-BFFFh) TEM de ficar: o CODIGO DESTE ARQUIVO (a pagina 2 e trocada durante o LDIR), mp_buf, a pilha (pagina 3) e todo buffer usado como origem/destino de mp_wrs/mp_rdd.
; O resto do programa PODE ficar na pagina 2 (como no MIDPLAY4/MAPPER2.MAC). No layout novo do YMSXTARI este codigo vai para a area _MPC (base fixa 4400h; build.ps1).

	.module mapper
	.globl _mp_tot
	.globl _mp_free_n
	.globl _mp_err
	.globl _mp_seg
	.globl _mp_off
	.globl _mp_n
	.globl _mp_dst
	.globl _mp_noei
	.globl _mp_src
	.globl _mp_buf
	.globl _mp_imgend
	.globl s__HEAP

EXTBIO	= 0xFFCA
HOKVLD	= 0xFB20

	.area _CODE

_mp_init::
	ld	a,(HOKVLD)
	and	a,#1
	jr	Z,mpno
	push	ix
	push	iy
	xor	a,a
	ld	de,#0x0402		; D=4 (MSX-DOS 2), E=2 (rotinas de mapper)
	ld	hl,#0
	ld	c,#0
	call	EXTBIO
	pop	iy
	pop	ix
	ld	(_mp_tot),a		; A = total de segmentos da mapper primaria
	ld	a,c
	ld	(_mp_free_n),a		; C = segmentos livres
	ld	a,h
	or	a,l
	jr	Z,mpno			; HL = tabela de saltos
	ld	(jall+1),hl		; +00h ALL_SEG
	push	hl
	ld	de,#3
	add	hl,de
	ld	(jfre+1),hl		; +03h FRE_SEG
	pop	hl
	push	hl
	ld	de,#0x24
	add	hl,de
	ld	(jput+1),hl		; +24h PUT_P2
	pop	hl
	ld	de,#0x27
	add	hl,de
	ld	(jget+1),hl		; +27h GET_P2
	ld	a,#1
	ret
mpno:
	xor	a,a
	ld	(_mp_tot),a
	ld	(_mp_free_n),a
	ret

_mp_alloc::
	push	ix
	push	iy
	xor	a,a			; A=0: segmento de usuario
	ld	b,a			; B=0: so a mapper primaria
	call	jall
	pop	iy
	pop	ix
	jr	C,alloc_no
	ld	b,a
	xor	a,a
	ld	(_mp_err),a
	ld	a,b
	ret
alloc_no:
	ld	a,#1
	ld	(_mp_err),a
	ld	a,#0xFF
	ret

_mp_free::				; A = segmento
	push	ix
	push	iy
	ld	b,#0
	call	jfre
	pop	iy
	pop	ix
	ret

_mp_get2::
	push	ix
	push	iy
	call	jget
	pop	iy
	pop	ix
	ret

_mp_rd::
	ld	hl,#_mp_buf
	ld	(_mp_dst),hl
_mp_rdd::				; destino em mp_dst (qualquer endereco abaixo de 8000h)
	push	ix
	push	iy
	ld	a,(_mp_off+1)
	and	a,#0x3F
	or	a,#0x80
	ld	h,a
	ld	a,(_mp_off)
	ld	l,a			; HL = 8000h + off (origem)
	ld	de,(_mp_dst)		; destino
	ld	bc,(_mp_n)
	call	mpmap
	ld	a,b
	or	a,c
	jr	Z,rd1
	ldir
rd1:	call	mpunm
	pop	iy
	pop	ix
	ret

_mp_wr::
	ld	hl,#_mp_buf
	ld	(_mp_src),hl
_mp_wrs::				; origem em mp_src (qualquer endereco abaixo de 8000h)
	push	ix
	push	iy
	ld	a,(_mp_off+1)
	and	a,#0x3F
	or	a,#0x80
	ld	d,a
	ld	a,(_mp_off)
	ld	e,a			; DE = 8000h + off (destino)
	ld	hl,(_mp_src)		; origem
	ld	bc,(_mp_n)
	call	mpmap
	ld	a,b
	or	a,c
	jr	Z,wr1
	ldir
wr1:	call	mpunm
	pop	iy
	pop	ix
	ret

; coloca o segmento mp_seg na pagina 2 (guarda o atual em mpold); DI
mpmap:
	di
	push	hl
	push	de
	push	bc
	call	jget
	ld	(mpold),a
	ld	a,(_mp_seg)
	call	jput
	pop	bc
	pop	de
	pop	hl
	ret

; volta o segmento original da pagina 2; EI
mpunm:
	push	hl
	push	de
	push	bc
	ld	a,(mpold)
	call	jput
	pop	bc
	pop	de
	pop	hl
	ld	a,(_mp_noei)		; modo de varredura do digidrum: nao reativa as interrupcoes
	or	a,a
	ret	NZ
	ei
	ret

; saltos para a tabela do MSX-DOS 2 (enderecos gravados por mp_init)
jall:	jp	0
jfre:	jp	0
jput:	jp	0
jget:	jp	0

_mp_imgend::				; palavra com o endereco do fim da imagem (inicio da area _HEAP)
	.dw	s__HEAP

	.area _DATA
_mp_tot::	.ds	1
_mp_free_n::	.ds	1
_mp_err::	.ds	1
_mp_seg::	.ds	1
_mp_off::	.ds	2
_mp_n::		.ds	2
_mp_dst::	.ds	2
_mp_noei::	.ds	1
_mp_src::	.ds	2
mpold:		.ds	1
	.area _MPB			; buffer de 256 B em area propria: o YMSXTARI o liga na pagina 3 (-Wl-a_MPB=0xD400), fora da imagem (Ajuste #81)
_mp_buf::	.ds	256
