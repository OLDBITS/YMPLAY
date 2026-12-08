; uifx.s - niveis do 'espectro' e dos medidores do YMSXTARI (V4), em assembly: a versao em C custava ~5 ms por quadro, e no modo de varredura do
; digidrum isso vira buraco na amostra.
;   ui_odd (entrada, bit 0): 1 = quadro impar (o pico cai 1 px so nos impares)
;   ui_levels(): cai 3 px/quadro (barras e medidores) e o pico 1 px a cada 2 quadros; depois, para cada voz A/B/C, le o volume (r8..r10 de fm_o)
;   e sobe o medidor da voz e a coluna do 'espectro' (coluna 0..23 = altura da nota em escala logaritmica, 2 colunas por oitava; so ruido = coluna 23).
	.module uifx
	.globl _ui_odd
	.globl _ui_levels
	.globl _fm_o
	.globl _sp_lvl
	.globl _sp_pk
	.globl _me_lvl
	.globl _me_pk

	.area _CODE

; decay: IX = niveis, IY = picos, B = quantidade, C = flag impar. Usa A, E. Preserva C.
ul_decay:
dc1:	ld	a,0(ix)
	or	a,a
	jr	Z,dc2
	sub	a,#3
	jr	NC,dc3
	xor	a,a
dc3:	ld	0(ix),a
dc2:	ld	e,a			; E = nivel atual
	ld	a,0(iy)			; pico
	cp	a,e
	jr	Z,dc4
	jr	C,dc4			; pico <= nivel
	bit	0,c
	jr	Z,dc4
	dec	a
	ld	0(iy),a
dc4:	inc	ix
	inc	iy
	djnz	dc1
	ret

; pcol: HL = periodo (0..4095) -> A = coluna 0 (grave) .. 23 (agudo)
ul_pcol:
	ld	bc,#0			; C = e (posicao do bit mais alto), B = ultimo valor baixo antes do deslocamento
pc1:	ld	a,h
	or	a,a
	jr	NZ,pc2
	ld	a,l
	cp	a,#2
	jr	C,pc3
pc2:	ld	b,l
	srl	h
	rr	l
	inc	c
	jr	pc1
pc3:	ld	a,c
	add	a,a			; 2 colunas por oitava
	bit	0,b
	jr	Z,pc4
	inc	a			; mais meia oitava se o bit seguinte e 1
pc4:	ld	b,a
	ld	a,#23
	sub	a,b
	ret

_ui_levels::
	push	ix
	push	iy
	ld	a,(_ui_odd)
	ld	c,a
	ld	ix,#_sp_lvl
	ld	iy,#_sp_pk
	ld	b,#24
	call	ul_decay
	ld	ix,#_me_lvl
	ld	iy,#_me_pk
	ld	b,#3
	call	ul_decay
	xor	a,a
	ld	(ul_v),a
ul_vl:	ld	a,(ul_v)
	ld	e,a
	ld	d,#0
	ld	hl,#_fm_o+8
	add	hl,de
	ld	a,(hl)			; volume da voz (bit 4 = envelope: usa 12)
	bit	4,a
	jr	Z,ul_a
	ld	a,#12
	jr	ul_b
ul_a:	and	a,#15
ul_b:	ld	b,a
	add	a,a
	add	a,b			; lv = volume * 3 (0..45 px)
	ld	(ul_lv),a
	ld	b,a
	ld	hl,#_me_lvl
	add	hl,de
	ld	a,(hl)
	cp	a,b
	jr	NC,ul_c
	ld	(hl),b			; sobe o medidor
	ld	a,b
ul_c:	ld	hl,#_me_pk
	add	hl,de
	cp	a,(hl)
	jr	C,ul_d
	jr	Z,ul_d
	ld	(hl),a			; sobe o pico
ul_d:	ld	a,b
	or	a,a
	jr	Z,ul_n			; voz muda
	ld	a,(_fm_o+7)		; mixer (bit 1 = desligado)
	ld	c,a
	ld	hl,#ul_tm
	add	hl,de
	ld	a,(hl)
	and	a,c
	jr	NZ,ul_noi		; tom desligado nesta voz
	ld	a,(ul_v)
	add	a,a
	ld	e,a			; DE = 2 * voz
	ld	hl,#_fm_o
	add	hl,de
	ld	e,(hl)			; periodo, byte baixo
	inc	hl
	ld	a,(hl)
	and	a,#15
	ld	h,a
	ld	l,e
	call	ul_pcol			; A = coluna
	jr	ul_col
ul_noi:	ld	a,(ul_v)
	ld	e,a
	ld	d,#0
	ld	hl,#ul_nm
	add	hl,de
	ld	a,(hl)
	and	a,c
	jr	NZ,ul_n			; ruido tambem desligado: nada a mostrar
	ld	a,#23			; so ruido: ponta aguda
ul_col:	ld	e,a
	ld	d,#0
	ld	hl,#_sp_lvl
	add	hl,de
	ld	a,(ul_lv)
	cp	a,(hl)
	jr	C,ul_e
	jr	Z,ul_e
	ld	(hl),a			; sobe a coluna
ul_e:	ld	a,(hl)
	ld	hl,#_sp_pk
	add	hl,de
	cp	a,(hl)
	jr	C,ul_n
	jr	Z,ul_n
	ld	(hl),a			; sobe o pico da coluna
ul_n:	ld	a,(ul_v)
	inc	a
	ld	(ul_v),a
	cp	a,#3
	jp	NZ,ul_vl
	pop	iy
	pop	ix
	ret

ul_tm:	.db	1, 2, 4			; mascaras de tom desligado por voz (bits 0..2 do mixer)
ul_nm:	.db	8, 16, 32		; mascaras de ruido desligado (bits 3..5)

	.area _DATA
_ui_odd::	.ds	1
ul_v:		.ds	1
ul_lv:		.ds	1
