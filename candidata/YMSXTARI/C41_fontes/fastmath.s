; fastmath.s - rotinas rapidas do YMPLAY (V3.0). Argumentos por variaveis globais (nao dependem da convencao do SDCC).
;
;   fm_scale: fm_out = min(0xFFFF, ((fm_in * fm_rf + 0x8000) >> 16) + fm_in * fm_rq)
;             EXATAMENTE o scale() em C (a referencia): reescala de periodo em ponto fixo q.16.
;             O produto fm_in * fm_rf vem de 4 tabelas de nibble montadas em C (fm_tab: T[t][n] = (n * fm_rf) << (4*t), 32 bits):
;             fm_n = 5 usa 2 consultas (fm_in < 32), 12 usa 3 (fm_in < 4096), 16 usa 4.
;   fm_read16: fm_rv[k] = *(fm_bp[k] + fm_f) para k = 0..13, e 14..15 se fm_np = 16  (le o registrador k do quadro fm_f nos cursores)
;   fm_write: grava fm_o[0..12] nos registradores 0..12 do PSG e fm_o[13] no registrador 13 se for diferente de 0xFF
; Nao usa IX nem IY.

	.module fastmath
	.globl _fm_in
	.globl _fm_n
	.globl _fm_rf
	.globl _fm_rq
	.globl _fm_out
	.globl _fm_f
	.globl _fm_bp
	.globl _fm_rv
	.globl _fm_o
	.globl _fm_tab
	.globl _fm_idx
	.globl _fm_mi
	.globl _fm_mo
	.globl _fm_scale
	.globl _fm_read16
	.globl _fm_np
	.globl _fm_write
	.globl _fm_burst
	.globl _fm_pollinit
	.globl _fm_pollend
	.globl _fm_vpoll
	.globl _fm_keys
	.globl _fm_dptr
	.globl _fm_drem
	.globl _fm_dn
	.globl _fm_dreg
	.globl _fm_dlast

	.area _CODE

_fm_scale::
	; memoria por slot (fm_idx 0..5): se fm_in for igual a fm_mi[idx], devolve fm_mo[idx] (a reescala e uma funcao pura)
	ld	a,(_fm_idx)
	add	a,a
	ld	e,a
	ld	d,#0
	ld	hl,#_fm_mi
	add	hl,de
	ld	bc,(_fm_in)
	ld	a,(hl)
	cp	a,c
	jr	NZ,sc_miss
	inc	hl
	ld	a,(hl)
	cp	a,b
	jr	NZ,sc_miss
	ld	hl,#_fm_mo
	add	hl,de
	ld	a,(hl)
	ld	(_fm_out),a
	inc	hl
	ld	a,(hl)
	ld	(_fm_out+1),a
	ret
sc_miss:
	ld	hl,#0			; acumulador de 32 bits: DE:HL
	ld	de,#0
	ld	a,(_fm_in)
	and	a,#0x0F
	call	sc_t0
	ld	a,(_fm_in)
	rrca
	rrca
	rrca
	rrca
	and	a,#0x0F
	call	sc_t1
	ld	a,(_fm_n)
	cp	a,#5
	jr	Z,sc_round		; n = 5: so 2 nibbles
	ld	a,(_fm_in+1)
	and	a,#0x0F
	call	sc_t2
	ld	a,(_fm_n)
	cp	a,#16
	jr	NZ,sc_round
	ld	a,(_fm_in+1)
	rrca
	rrca
	rrca
	rrca
	and	a,#0x0F
	call	sc_t3
sc_round:
	ld	a,h
	add	a,#0x80			; +0x8000 (arredondamento)
	ld	h,a
	jr	NC,sc_q
	inc	de
sc_q:
	ex	de,hl			; HL = 16 bits altos do produto arredondado
	ld	a,(_fm_rq)		; parte inteira da razao (0 para clock >= 1789774)
	or	a,a
	jr	Z,sc_store
	ld	de,(_fm_in)
sc_qloop:
	add	hl,de
	jr	C,sc_sat
	dec	a
	jr	NZ,sc_qloop
sc_store:
	ld	(_fm_out),hl
	ex	de,hl			; DE = resultado
	ld	a,(_fm_idx)
	add	a,a
	ld	c,a
	ld	b,#0
	ld	hl,#_fm_mi
	add	hl,bc
	ld	bc,(_fm_in)
	ld	(hl),c
	inc	hl
	ld	(hl),b
	ld	hl,#_fm_mo
	ld	a,(_fm_idx)
	add	a,a
	ld	c,a
	ld	b,#0
	add	hl,bc
	ld	(hl),e
	inc	hl
	ld	(hl),d
	ret
sc_sat:
	ld	hl,#0xFFFF
	jr	sc_store

sc_t0:
	add	a,a
	add	a,a			; A = nibble * 4
	add	a,#<_fm_t0
	ld	c,a
	ld	a,#>_fm_t0
	adc	a,#0
	ld	b,a			; BC = &_fm_t0[nibble]
	ld	a,(bc)
	add	a,l
	ld	l,a
	inc	bc
	ld	a,(bc)
	adc	a,h
	ld	h,a
	inc	bc
	ld	a,(bc)
	adc	a,e
	ld	e,a
	inc	bc
	ld	a,(bc)
	adc	a,d
	ld	d,a			; DE:HL += entrada de 32 bits
	ret
sc_t1:
	add	a,a
	add	a,a			; A = nibble * 4
	add	a,#<_fm_t1
	ld	c,a
	ld	a,#>_fm_t1
	adc	a,#0
	ld	b,a			; BC = &_fm_t1[nibble]
	ld	a,(bc)
	add	a,l
	ld	l,a
	inc	bc
	ld	a,(bc)
	adc	a,h
	ld	h,a
	inc	bc
	ld	a,(bc)
	adc	a,e
	ld	e,a
	inc	bc
	ld	a,(bc)
	adc	a,d
	ld	d,a			; DE:HL += entrada de 32 bits
	ret
sc_t2:
	add	a,a
	add	a,a			; A = nibble * 4
	add	a,#<_fm_t2
	ld	c,a
	ld	a,#>_fm_t2
	adc	a,#0
	ld	b,a			; BC = &_fm_t2[nibble]
	ld	a,(bc)
	add	a,l
	ld	l,a
	inc	bc
	ld	a,(bc)
	adc	a,h
	ld	h,a
	inc	bc
	ld	a,(bc)
	adc	a,e
	ld	e,a
	inc	bc
	ld	a,(bc)
	adc	a,d
	ld	d,a			; DE:HL += entrada de 32 bits
	ret
sc_t3:
	add	a,a
	add	a,a			; A = nibble * 4
	add	a,#<_fm_t3
	ld	c,a
	ld	a,#>_fm_t3
	adc	a,#0
	ld	b,a			; BC = &_fm_t3[nibble]
	ld	a,(bc)
	add	a,l
	ld	l,a
	inc	bc
	ld	a,(bc)
	adc	a,h
	ld	h,a
	inc	bc
	ld	a,(bc)
	adc	a,e
	ld	e,a
	inc	bc
	ld	a,(bc)
	adc	a,d
	ld	d,a			; DE:HL += entrada de 32 bits
	ret

_fm_read16::
	ld	bc,(_fm_f)
	ld	hl,(_fm_bp+0)
	add	hl,bc
	ld	a,(hl)
	ld	(_fm_rv+0),a
	ld	hl,(_fm_bp+2)
	add	hl,bc
	ld	a,(hl)
	ld	(_fm_rv+1),a
	ld	hl,(_fm_bp+4)
	add	hl,bc
	ld	a,(hl)
	ld	(_fm_rv+2),a
	ld	hl,(_fm_bp+6)
	add	hl,bc
	ld	a,(hl)
	ld	(_fm_rv+3),a
	ld	hl,(_fm_bp+8)
	add	hl,bc
	ld	a,(hl)
	ld	(_fm_rv+4),a
	ld	hl,(_fm_bp+10)
	add	hl,bc
	ld	a,(hl)
	ld	(_fm_rv+5),a
	ld	hl,(_fm_bp+12)
	add	hl,bc
	ld	a,(hl)
	ld	(_fm_rv+6),a
	ld	hl,(_fm_bp+14)
	add	hl,bc
	ld	a,(hl)
	ld	(_fm_rv+7),a
	ld	hl,(_fm_bp+16)
	add	hl,bc
	ld	a,(hl)
	ld	(_fm_rv+8),a
	ld	hl,(_fm_bp+18)
	add	hl,bc
	ld	a,(hl)
	ld	(_fm_rv+9),a
	ld	hl,(_fm_bp+20)
	add	hl,bc
	ld	a,(hl)
	ld	(_fm_rv+10),a
	ld	hl,(_fm_bp+22)
	add	hl,bc
	ld	a,(hl)
	ld	(_fm_rv+11),a
	ld	hl,(_fm_bp+24)
	add	hl,bc
	ld	a,(hl)
	ld	(_fm_rv+12),a
	ld	hl,(_fm_bp+26)
	add	hl,bc
	ld	a,(hl)
	ld	(_fm_rv+13),a
	ld	a,(_fm_np)
	cp	a,#16
	ret	NZ
	ld	hl,(_fm_bp+28)
	add	hl,bc
	ld	a,(hl)
	ld	(_fm_rv+14),a
	ld	hl,(_fm_bp+30)
	add	hl,bc
	ld	a,(hl)
	ld	(_fm_rv+15),a
	ret

_fm_write::
	ld	hl,#_fm_o
	xor	a,a
	ld	e,#13
wr_loop:
	out	(#0xA0),a
	ld	d,a
	ld	a,(hl)
	out	(#0xA1),a
	inc	hl
	ld	a,d
	inc	a
	dec	e
	jr	NZ,wr_loop
	ld	a,(hl)			; r13: 0xFF = nao grava
	cp	a,#0xFF
	ret	Z
	ld	a,#13
	out	(#0xA0),a
	ld	a,(hl)
	out	(#0xA1),a
	ret

; ---------- digidrum: modo de VARREDURA (sem interrupcoes) ----------
; A interrupcao do video (BIOS/DOS) custa ~3,6 ms por quadro de video (medido): enquanto a musica tem digidrum o programa roda com as
; interrupcoes desligadas, detecta o quadro lendo o flag F do VDP (porta 99h, bit 7), mantem o JIFFY (FC9Eh) por conta propria e le o teclado
; pela matriz (PPI). fm_pollinit/fm_pollend ligam/desligam o modo.
JIFFY = 0xFC9E

_fm_pollinit::
	di
	xor	a,a
	out	(#0x99),a
	ld	a,#0x8F			; R#15 = 0: a porta 99h le o registrador de status S#0
	out	(#0x99),a
	ret

_fm_pollend::
	ei
	ret

; A = 1 se o flag de quadro estava ligado (le/limpa S#0 e conta o JIFFY), senao 0
_fm_vpoll::
	in	a,(#0x99)
	rlca
	jr	NC,vp_no
	ld	hl,(JIFFY)
	inc	hl
	ld	(JIFFY),hl
	ld	a,#1
	ret
vp_no:
	xor	a,a
	ret

; A = 1 se alguma tecla da matriz do teclado (linhas 0..8) esta pressionada
_fm_keys::
	ld	d,#9
	ld	e,#0
ky_loop:
	in	a,(#0xAA)
	and	a,#0xF0
	or	a,e
	out	(#0xAA),a
	in	a,(#0xA9)
	cp	a,#0xFF
	jr	NZ,ky_yes
	inc	e
	dec	d
	jr	NZ,ky_loop
	xor	a,a
	ret
ky_yes:
	ld	a,#1
	ret

; fm_burst: toca amostras de digidrum (modo de varredura). Seleciona o registrador fm_dreg e escreve fm_drem bytes a partir de fm_dptr na
; porta de dados do PSG, um por periodo (fm_dn voltas de DJNZ entre as amostras). Para quando as amostras acabam OU quando o flag de quadro
; do VDP liga (conta o JIFFY e volta ao laco principal). Atualiza fm_dptr, fm_drem e fm_dlast (ultimo valor escrito). fm_dn >= 1.
; Periodo por amostra = 106 + 14 * fm_dn ciclos no openMSX (13 + 1 de espera do M1 por DJNZ; MEDIDO) quando o ramo do poll nao dispara.
_fm_burst::
	ld	a,(_fm_dreg)
	out	(#0xA0),a
	ld	hl,(_fm_dptr)
	ld	de,(_fm_drem)
bu_loop:
	ld	a,(hl)
	out	(#0xA1),a
	inc	hl
	dec	de
	ld	a,d
	or	a,e
	jr	Z,bu_end
	in	a,(#0x99)
	rlca
	jr	C,bu_frame
	ld	a,(_fm_dn)
	ld	b,a
bu_wait:
	djnz	bu_wait
	jr	bu_loop
bu_frame:
	push	hl
	ld	hl,(JIFFY)
	inc	hl
	ld	(JIFFY),hl
	pop	hl
bu_end:
	ld	(_fm_dptr),hl
	ld	(_fm_drem),de
	dec	hl
	ld	a,(hl)
	ld	(_fm_dlast),a
	ret
	.area _ENG3			; estado do fastmath em area propria: o YMSXTARI a liga na pagina 3 (-Wl-a_ENG3=0xD360), fora da imagem (Ajuste #110)
_fm_in::	.ds	2
_fm_n::		.ds	1
_fm_rf::	.ds	2
_fm_rq::	.ds	1
_fm_out::	.ds	2
_fm_f::		.ds	2
_fm_bp::	.ds	32
_fm_rv::	.ds	16
_fm_np::	.ds	1
_fm_o::		.ds	14
_fm_idx::	.ds	1
_fm_mi::	.ds	12
_fm_mo::	.ds	12
	.area _FMT			; 4 tabelas de 64 B em area propria: o YMSXTARI as liga na pagina 3 (-Wl-a_FMT=0xD500), fora da imagem (Ajuste #81)
_fm_tab::
_fm_t0::	.ds	64
_fm_t1::	.ds	64
_fm_t2::	.ds	64
_fm_t3::	.ds	64
	.area _ENG3
_fm_dptr::	.ds	2
_fm_drem::	.ds	2
_fm_dn::	.ds	1
_fm_dreg::	.ds	1
_fm_dlast::	.ds	1
