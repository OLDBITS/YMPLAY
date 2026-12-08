; lh5fast.s - Y253: partes quentes do descompactador lh5 em assembly (so no YMSXTARI; -DLH5_ASM / -DLH5_ASMLIT, ver lh5.c).
;  _fillbuf(n): mesma semantica do fillbuf em C:  bitbuf <<= n; enquanto n > bitcount { n -= bitcount; bitbuf |= subbitbuf << n; subbitbuf = lh5_in(); bitcount = 8 }
;               bitcount -= n; bitbuf |= subbitbuf >> bitcount.     n chega em A (sdcccall(1)); nao usa IX/IY.
;  _lh5_lits(): corrida de LITERAIS (so com LH5_CTB = 9): enquanto houver bloco, espaco na janela e dado, e o proximo simbolo for um literal (c_table[bitbuf >> 7] < 256),
;               decodifica-o (consome c_len[j] bits), grava na janela e avanca loc/count. Sai SEM consumir nada quando: blocksize = 0, loc = 8192, count >= orig,
;               lh5_abort, ou o proximo simbolo nao e literal (copia ou arvore): o C trata esse caso. Entradas/saidas: lf_loc, lf_count, lf_orig, lf_ctab, lf_clen, blocksize.
	.module lh5fast
	.globl _fillbuf
	.globl _lh5_lits
	.globl _bitbuf
	.globl _subbitbuf
	.globl _bitcount
	.globl _lh5_in
	.globl _lh5_abort
	.globl _lh5_dtext
	.globl _blocksize
	.globl _lf_loc
	.globl _lf_count
	.globl _lf_orig
	.globl _lf_ctab
	.globl _lf_clen
	.globl _inpos
	.globl _inrem
	.globl _over

	.area _CODE

_fillbuf::
	ld	c,a			; C = n
	ld	hl,(_bitbuf)
	cp	a,#8
	jr	C,fb_lt8
	ld	h,l			; n >= 8: bitbuf <<= 8 de uma vez
	ld	l,#0
	sub	a,#8
fb_lt8:	or	a,a
	jr	Z,fb_sk
	ld	b,a
fb_sh:	add	hl,hl			; resto do deslocamento
	djnz	fb_sh
fb_sk:	ld	(_bitbuf),hl
fb_w:	ld	a,(_bitcount)
	ld	b,a			; B = bitcount
	ld	a,c
	cp	a,b			; n - bitcount
	jr	C,fb_x			; n < bitcount
	jr	Z,fb_x			; n == bitcount
	sub	a,b			; n -= bitcount (>= 1)
	ld	c,a
	ld	b,a
	ld	a,(_subbitbuf)
	ld	e,a
	ld	d,#0
fb_s2:	sla	e			; DE = subbitbuf << n
	rl	d
	djnz	fb_s2
	ld	hl,(_bitbuf)
	ld	a,l
	or	a,e
	ld	l,a
	ld	a,h
	or	a,d
	ld	h,a
	ld	(_bitbuf),hl
	ld	a,c
	ld	(fb_n),a
	call	_lh5_in
	ld	(_subbitbuf),a
	ld	a,#8
	ld	(_bitcount),a
	ld	a,(fb_n)
	ld	c,a
	jr	fb_w
fb_x:	ld	a,(_bitcount)
	sub	a,c			; bitcount -= n
	ld	(_bitcount),a
	ld	b,a
	ld	a,(_subbitbuf)
	inc	b
	dec	b
	jr	Z,fb_or
fb_r:	srl	a			; subbitbuf >> bitcount
	djnz	fb_r
fb_or:	ld	hl,(_bitbuf)
	or	a,l
	ld	l,a
	ld	(_bitbuf),hl
	ret

_lh5_lits::
	ld	a,(_lh5_abort)
	or	a,a
	ret	NZ
	ld	a,(_over)			; leu alem do fim: o estado do C tem bits zero "fantasma" fora de inbuf: so o C continua
	or	a,a
	ret	NZ
	ld	hl,(_blocksize)		; limite = min(blocksize, 8192 - loc, orig - count, 1024)
	ld	de,(_lf_loc)
	push	hl
	ld	hl,#0x2000
	or	a,a
	sbc	hl,de
	ex	de,hl			; DE = espaco na janela
	pop	hl
	call	li_min
	push	hl
	ld	hl,(_lf_orig)
	ld	de,(_lf_count)
	or	a,a
	sbc	hl,de
	ld	b,h
	ld	c,l			; BC = (orig - count) baixo
	ld	hl,(_lf_orig+2)
	ld	de,(_lf_count+2)
	sbc	hl,de
	ld	a,h
	or	a,l
	pop	hl
	jr	NZ,li_nr		; restam mais de 65535: sem limite por aqui
	ld	d,b
	ld	e,c
	call	li_min
li_nr:	ld	de,#1024		; fatia curta: o ESC (lh5_abort) e visto a cada fatia
	call	li_min
	ld	(li_lim),hl
	ld	(li_n),hl
	ld	a,h
	or	a,l
	ret	Z
; ---- leitor de bits por ponteiro: (p, o) = byte e deslocamento (0..7) do 1o bit nao consumido dentro de inbuf ----
	ld	a,(_inpos)		; q = bytes ja lidos do registro atual
	ld	(li_q),a
	ld	b,a
	ld	a,#128
	sub	a,b
	ld	c,a			; C = 128 - q
	ld	hl,(_inrem+2)
	ld	a,h
	or	a,l
	jr	NZ,li_l1		; inrem >= 65536
	ld	hl,(_inrem)
	ld	a,h
	or	a,a
	jr	NZ,li_l1
	ld	a,l
	cp	a,c
	jr	NC,li_l1		; inrem >= 128 - q
	ld	c,a			; C = inrem
li_l1:	ld	a,b
	add	a,c
	ld	(li_lim8),a		; lim = ultimo byte valido do registro + 1
	ld	a,(_bitcount)		; S = q*8 - bitcount - 16 (posicao do 1o bit de bitbuf em inbuf)
	add	a,#16
	ld	e,a
	ld	d,#0
	ld	a,(li_q)
	ld	l,a
	ld	h,#0
	add	hl,hl
	add	hl,hl
	add	hl,hl
	or	a,a
	sbc	hl,de
	ret	C			; S < 0: os bits estao no registro anterior; o C anda um simbolo
	ld	a,l
	and	a,#7
	ld	(li_o),a
	srl	h
	rr	l
	srl	h
	rr	l
	srl	h
	rr	l
	ld	a,l
	ld	(li_p),a
	ld	hl,#_lh5_dtext
	ld	de,(_lf_loc)
	add	hl,de
	ld	(li_ptr),hl
li_lp:	ld	hl,#0xD107		; V = inbuf[p]:inbuf[p+1], deslocado de o bits
	ld	a,(li_p)
	ld	e,a
	ld	d,#0
	add	hl,de
	ld	d,(hl)
	inc	hl
	ld	e,(hl)
	ex	de,hl
	ld	a,(li_o)
	or	a,a
	jr	Z,li_s0
	ld	b,a
li_s1:	add	hl,hl
	djnz	li_s1
li_s0:	ld	a,l			; deslocamento na c_table = H*4 + (L>>7)*2
	rlca
	and	a,#1
	add	a,a
	ld	c,a
	ld	b,#0
	ld	l,h
	ld	h,#0
	add	hl,hl
	add	hl,hl
	add	hl,bc
	ex	de,hl
	ld	hl,(_lf_ctab)
	add	hl,de
	ld	e,(hl)
	inc	hl
	ld	d,(hl)			; DE = j
	ld	a,d
	or	a,a
	jr	NZ,li_ex		; j >= 256: copia ou arvore (o C trata)
	ld	a,e
	ld	(li_j),a
	ld	hl,(_lf_clen)
	ld	d,#0
	add	hl,de
	ld	c,(hl)			; C = comprimento do codigo
	ld	a,(li_o)
	add	a,c			; o + len
	ld	b,a
	rrca
	rrca
	rrca
	and	a,#0x1F			; bytes a avancar
	ld	c,a
	ld	a,b
	and	a,#7
	ld	d,a			; D = novo o
	ld	a,(li_p)
	add	a,c
	ld	e,a			; E = novo p
	add	a,#2			; o estado novo exige os bytes ate p + 2 (+1 se o > 0): tem de caber em lim
	ld	b,a
	ld	a,d
	or	a,a
	jr	Z,li_c1
	inc	b
li_c1:	ld	a,(li_lim8)
	cp	a,b
	jr	C,li_ex			; nao cabe: para ANTES de consumir este simbolo
	ld	a,e
	ld	(li_p),a
	ld	a,d
	ld	(li_o),a
	ld	hl,(li_ptr)
	ld	a,(li_j)
	ld	(hl),a			; janela[loc] = j
	inc	hl
	ld	(li_ptr),hl
	ld	hl,(li_n)
	dec	hl
	ld	(li_n),hl
	ld	a,h
	or	a,l
	jr	NZ,li_lp
li_ex:	ld	hl,(li_lim)		; consumidos = limite - restantes
	ld	de,(li_n)
	or	a,a
	sbc	hl,de
	ld	b,h
	ld	c,l
	ld	hl,(_lf_loc)
	add	hl,bc
	ld	(_lf_loc),hl
	ld	hl,(_blocksize)
	or	a,a
	sbc	hl,bc
	ld	(_blocksize),hl
	ld	hl,(_lf_count)
	add	hl,bc
	ld	(_lf_count),hl
	jr	NC,li_cv
	ld	hl,(_lf_count+2)
	inc	hl
	ld	(_lf_count+2),hl
li_cv:	ld	hl,#0xD107		; estado (p, o) -> bitbuf / subbitbuf / bitcount / inpos / inrem do C
	ld	a,(li_p)
	ld	e,a
	ld	d,#0
	add	hl,de
	ld	d,(hl)
	inc	hl
	ld	e,(hl)
	inc	hl
	ld	b,(hl)			; B = inbuf[p+2] (so vale se o > 0)
	ex	de,hl			; HL = inbuf[p]:inbuf[p+1]
	ld	a,(li_o)
	or	a,a
	jr	Z,li_c3
	ld	c,a
	ld	a,b
li_c2:	add	a,a			; entra o bit de cima de inbuf[p+2]
	adc	hl,hl
	dec	c
	jr	NZ,li_c2
li_c3:	ld	(_bitbuf),hl
	ld	a,(li_o)
	or	a,a
	jr	Z,li_d0
	ld	b,a
	ld	a,#8
	sub	a,b
	ld	(_bitcount),a		; bitcount = 8 - o
	ld	a,(li_p)
	add	a,#3			; q' = p + 3
	jr	li_d1
li_d0:	xor	a,a
	ld	(_bitcount),a
	ld	a,(li_p)
	add	a,#2			; q' = p + 2
li_d1:	ld	(li_qn),a
	ld	e,a
	ld	d,#0
	ld	hl,#0xD106
	add	hl,de
	ld	a,(hl)			; subbitbuf = inbuf[q' - 1]
	ld	(_subbitbuf),a
	ld	a,(li_q)
	ld	c,a
	ld	a,(li_qn)
	ld	b,a
	sub	a,c			; bytes lidos a mais
	ld	e,a
	ld	d,#0
	ld	a,b
	ld	(_inpos),a
	xor	a,a
	ld	(_inpos+1),a
	ld	hl,(_inrem)
	or	a,a
	sbc	hl,de
	ld	(_inrem),hl
	ret	NC
	ld	hl,(_inrem+2)
	dec	hl
	ld	(_inrem+2),hl
	ret

li_min:					; HL = min(HL, DE) sem sinal
	push	hl
	or	a,a
	sbc	hl,de
	pop	hl
	ret	C
	ex	de,hl
	ret

	.area _DATA
fb_n:	.ds	1
li_lim:	.ds	2
li_n:	.ds	2
li_ptr:	.ds	2
li_q:	.ds	1
li_o:	.ds	1
li_p:	.ds	1
li_qn:	.ds	1
li_j:	.ds	1
li_lim8:	.ds	1