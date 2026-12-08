; vdp.s - primitivas de VRAM e chamadas de BIOS para a tela SCREEN 1 do YMSXTARI (V4).
; Interface C sem parametros em registrador (como mapper.s): argumentos em variaveis globais.
;   vw_addr = endereco da VRAM; vw_src = origem/destino na RAM; vw_n = quantidade; vw_val = valor de preenchimento
;   void vw_blk(void)   RAM -> VRAM        void vr_blk(void)  VRAM -> RAM        void vw_fill(void)  vw_val x vw_n
;   void bios_init32(void) / bios_inittxt(void)   chamam INIT32 (006Fh) / INITXT (006Ch) da ROM principal por CALSLT
	.module vdp
	.globl _vw_addr
	.globl _vw_src
	.globl _vw_n
	.globl _vw_val
	.globl _vw_blk
	.globl _vr_blk
	.globl _vw_fill
	.globl _bios_init32
	.globl _bios_inittxt
	.globl _kb_rows
	.globl _kbuf_flush
	.globl _pat_init
	.globl _vdp_wr
	.globl _mp_noei
	.globl _spec_fill
	.globl _sr_r
	.globl _sr_buf
	.globl _sp_lvl
	.globl _sp_pk
	.globl _me_lvl
	.globl _me_pk

CALSLT	= 0x001C
EXPTBL	= 0xFCC1

	.area _CODE

; Gravacoes/leituras da VRAM com as INTERRUPCOES DESLIGADAS: a interrupcao de video da BIOS le o status do VDP (IN 99h), o que zera o "trinco" do endereco
; (2 bytes na porta 99h); se ela caisse entre os dois OUT, os bytes iriam para outro endereco (relogio com falhas, Ajuste #10). vx_ei religa (a nao ser no modo de varredura).
_vw_blk::
	di
	ld	a,(_vw_addr)
	out	(#0x99),a
	ld	a,(_vw_addr+1)
	and	a,#0x3F
	or	a,#0x40
	out	(#0x99),a
	ld	hl,(_vw_src)
	ld	bc,(_vw_n)
	ld	a,b
	or	a,c
	jr	Z,vx_ei
vb1:	ld	a,(hl)
	out	(#0x98),a
	inc	hl
	dec	bc
	ld	a,b
	or	a,c
	jr	NZ,vb1
vx_ei:	ld	a,(_mp_noei)		; modo de varredura do digidrum: as interrupcoes continuam desligadas
	or	a,a
	ret	NZ
	ei
	ret

_vw_fill::
	di
	ld	a,(_vw_addr)
	out	(#0x99),a
	ld	a,(_vw_addr+1)
	and	a,#0x3F
	or	a,#0x40
	out	(#0x99),a
	ld	bc,(_vw_n)
	ld	a,(_vw_val)
	ld	e,a
	ld	a,b
	or	a,c
	jr	Z,vx_ei
vf1:	ld	a,e
	out	(#0x98),a
	dec	bc
	ld	a,b
	or	a,c
	jr	NZ,vf1
	jr	vx_ei

_vr_blk::
	di
	ld	a,(_vw_addr)
	out	(#0x99),a
	ld	a,(_vw_addr+1)
	and	a,#0x3F
	out	(#0x99),a
	ld	hl,(_vw_src)
	ld	bc,(_vw_n)
	ld	a,b
	or	a,c
	jr	Z,vx_ei
vr1:	in	a,(#0x98)
	ld	(hl),a
	inc	hl
	dec	bc
	ld	a,b
	or	a,c
	jr	NZ,vr1
	jr	vx_ei
; vdp_wr: escreve o registrador do VDP numero vw_n (0..46) com o valor vw_val (DI como as demais rotinas de VRAM)
_vdp_wr::
	di
	ld	a,(_vw_val)
	out	(#0x99),a
	ld	a,(_vw_n)
	or	a,#0x80
	out	(#0x99),a
	jp	vx_ei

; chama uma rotina da BIOS (IX = endereco) na ROM principal; preserva IX/IY do C; EI ao voltar
_bios_init32::
	ld	hl,#0x006F
	jr	bios_go
_bios_inittxt::
	ld	hl,#0x006C
bios_go:
	push	ix
	push	iy
	push	hl
	pop	ix
	ld	a,(EXPTBL)
	ld	iy,#0
	ld	h,a
	ld	l,#0
	push	hl
	pop	iy			; IYh = slot da ROM principal
	call	CALSLT
	pop	iy
	pop	ix
	ei
	ret

; kb_rd: le as linhas 4..8 da matriz do teclado para kb_rows[0..4] (bit = 1: tecla pressionada).
;   4: R Q P O N M L K | 5: Z Y X W V U T S | 6: F3 F2 F1 CODE CAPS GRAPH CTRL SHIFT | 7: RET SEL BS STOP TAB ESC F5 F4 | 8: RIGHT DOWN UP LEFT DEL INS HOME SPACE
_kb_rd::
	di				; a interrupcao da BIOS tambem varre o teclado (porta AAh): DI durante a leitura (LD A,I nao serve para guardar o estado: erra se uma interrupcao cai nele)
	ld	hl,#_kb_rows
	ld	e,#4
kr1:	in	a,(#0xAA)
	and	a,#0xF0
	or	a,e
	out	(#0xAA),a
	in	a,(#0xA9)
	cpl
	ld	(hl),a
	inc	hl
	inc	e
	ld	a,e
	cp	a,#9
	jr	NZ,kr1
	ld	a,(_mp_noei)		; modo de varredura do digidrum: as interrupcoes continuam desligadas
	or	a,a
	ret	NZ
	ei
	ret
	.globl _kb_rd
; spec_fill: monta em sr_buf os 32 tiles da linha sr_r (0 = topo .. 5 = base) do 'espectro' (sp_lvl/sp_pk, 24 colunas) e dos medidores (me_lvl/me_pk, 3 colunas).
; Tile da linha de altura y0 = (5-r)*8 px: h > y0 -> barra (n = min(h-y0, 8) px: base + n-1, base = 8 (amarelo) na linha do topo, 0 (verde) nas demais);
; senao, se y0 < pico <= y0+8 -> linha de pico (24 + 7 - ((p-1) & 7)); senao 32 (espaco). Em assembly porque a versao em C custava ~6 ms por linha.
_spec_fill::
	push	ix			; o SDCC usa IX como ponteiro de quadro: preservar
	ld	a,(_sr_r)
	ld	b,a
	ld	a,#5
	sub	a,b
	add	a,a
	add	a,a
	add	a,a
	ld	b,a			; B = y0
	ld	d,#0
	ld	a,(_sr_r)
	or	a,a
	jr	NZ,sf0
	ld	d,#8			; D = base de cor (amarelo na linha do topo)
sf0:	ld	ix,#_sp_lvl
	ld	hl,#_sr_buf
	ld	c,#24
sf1:	ld	a,0(ix)
	ld	e,24(ix)
	call	sf_tile
	ld	(hl),a
	inc	hl
	inc	ix
	dec	c
	jr	NZ,sf1
	ld	(hl),#32		; colunas 25..26 (A B C ficam juntos nas colunas 27..29, Y133/Y140)
	inc	hl
	ld	(hl),#32
	inc	hl
	ld	ix,#_me_lvl
	ld	c,#3
sf2:	ld	a,0(ix)
	ld	e,3(ix)
	call	sf_tile
	ld	(hl),a
	inc	hl
	inc	ix
	dec	c
	jr	NZ,sf2
	ld	(hl),#32		; coluna 30
	pop	ix
	ret

; A = h, E = pico, B = y0, D = base -> A = codigo do tile (C e HL preservados)
sf_tile:
	cp	a,b
	jr	Z,sft_pk
	jr	C,sft_pk
	sub	a,b			; n = h - y0
	cp	a,#8
	jr	C,sft_1
	ld	a,#8
sft_1:	dec	a
	add	a,d
	ret
sft_pk:	ld	a,e
	cp	a,b
	jr	Z,sft_sp
	jr	C,sft_sp
	sub	a,b			; p - y0 (>= 1)
	cp	a,#9
	jr	NC,sft_sp
	ld	a,e
	dec	a
	and	a,#7
	neg
	add	a,#31			; 31 - ((p-1) & 7)
	ret
sft_sp:	ld	a,b			; tracao na base (Y135): na linha de baixo (y0 = 0) o espaco vira a barra de 1 px (codigo 0)
	or	a,a
	ld	a,#32
	ret	NZ
	xor	a,a
	ret
; pat_init: gera os padroes de caractere da tela (VRAM 0000h + codigo*8): barras verde (0..7) e amarela (8..15) de 1..8 px com 6 px de largura (7Eh), letras INVERTIDAS 16..21 ("SHFREP", glifo da fonte
; da BIOS em 0100h+(c-32)*8 complementado), picos 24..31 (linha de 1 px), progresso 240..247 (k px da esquerda, linhas 2..5), trilha 248, bolinhas 249 (cheia) e 250 (vazia).
; Em assembly: o mesmo em C custava ~500 B a mais (o SDCC gera codigo grande para esses lacos).
_pat_init::
	di
	ld	d,#0
pi_b:	ld	a,d			; barras: k = (codigo & 7) + 1 px de baixo para cima
	and	a,#7
	inc	a
	ld	e,a
	ld	a,d
	call	pi_seta
	ld	c,#0
pi_b2:	ld	a,c
	add	a,e
	cp	a,#8
	ld	a,#0
	jr	C,pi_b3
	ld	a,#0x7E
pi_b3:	out	(#0x98),a
	inc	c
	ld	a,c
	cp	a,#8
	jr	NZ,pi_b2
	inc	d
	ld	a,d
	cp	a,#16
	jr	NZ,pi_b
	ld	d,#24
pi_p:	ld	a,d			; picos: linha k = codigo - 24
	call	pi_seta
	ld	a,d
	sub	a,#24
	ld	e,a
	ld	c,#0
pi_p2:	ld	a,c
	cp	a,e
	ld	a,#0
	jr	NZ,pi_p3
	ld	a,#0x7E
pi_p3:	out	(#0x98),a
	inc	c
	ld	a,c
	cp	a,#8
	jr	NZ,pi_p2
	inc	d
	ld	a,d
	cp	a,#32
	jr	NZ,pi_p
	ld	d,#240
pi_g:	ld	a,d			; progresso: k = codigo - 239 px preenchidos da esquerda
	call	pi_seta
	ld	a,d
	sub	a,#239
	ld	b,a
	ld	a,#8
	sub	a,b
	ld	b,a			; B = 8 - k deslocamentos
	ld	e,#0xFF
	jr	Z,pi_g1
pi_g0:	sla	e
	djnz	pi_g0
pi_g1:	ld	c,#0
pi_g2:	ld	a,c
	sub	a,#2
	cp	a,#4			; linhas 2..5
	ld	a,#0
	jr	NC,pi_g3
	ld	a,e
pi_g3:	out	(#0x98),a
	inc	c
	ld	a,c
	cp	a,#8
	jr	NZ,pi_g2
	inc	d
	ld	a,d
	cp	a,#248
	jr	NZ,pi_g
	ld	a,#248			; trilha vazia + as duas bolinhas: 24 bytes consecutivos de uma tabela
	call	pi_seta
	ld	hl,#pi_tab
	ld	b,#24
pi_t:	ld	a,(hl)
	out	(#0x98),a
	inc	hl
	djnz	pi_t
	ld	hl,#pi_let		; letras invertidas
	ld	d,#16
pi_l:	ld	a,(hl)
	inc	hl
	push	hl
	sub	a,#32
	ld	l,a
	ld	h,#0
	add	hl,hl
	add	hl,hl
	add	hl,hl
	ld	bc,#0x100
	add	hl,bc
	ld	a,l			; endereco de LEITURA da fonte
	out	(#0x99),a
	ld	a,h
	and	a,#0x3F
	out	(#0x99),a
	nop
	nop
	nop
	ld	hl,#_pi_buf
	ld	b,#8
pi_l2:	in	a,(#0x98)
	cpl
	ld	(hl),a
	inc	hl
	djnz	pi_l2
	ld	a,d
	call	pi_seta
	ld	hl,#_pi_buf
	ld	b,#8
pi_l3:	ld	a,(hl)
	out	(#0x98),a
	inc	hl
	djnz	pi_l3
	pop	hl
	inc	d
	ld	a,d
	cp	a,#22
	jr	NZ,pi_l
	jp	vx_ei
pi_seta:				; endereco de ESCRITA = A * 8
	ld	l,a
	ld	h,#0
	add	hl,hl
	add	hl,hl
	add	hl,hl
	ld	a,l
	out	(#0x99),a
	ld	a,h
	or	a,#0x40
	out	(#0x99),a
	ret
pi_tab:	.db	0, 0, 0, 0xFF, 0xFF, 0, 0, 0			; 248 trilha
	.db	0, 0x70, 0xF8, 0xF8, 0xF8, 0x70, 0, 0		; 249 bolinha cheia 5x5
	.db	0, 0x70, 0x88, 0x88, 0x88, 0x70, 0, 0		; 250 bolinha vazia
pi_let:	.ascii	"SHFREP"
; kbuf_flush: esvazia o buffer de teclado da BIOS (GETPNT = PUTPNT): as teclas F1..F4 do programa viram texto de tecla de funcao
_kbuf_flush::
	di
	ld	hl,(0xF3F8)
	ld	(0xF3FA),hl
	ei
	ret

	.area _DATA
_vw_addr::	.ds	2
_vw_src::	.ds	2
_vw_n::		.ds	2
_vw_val::	.ds	1
_kb_rows::	.ds	5
_pi_buf::	.ds	8
_sr_r::		.ds	1
	.area _ENG2			; buffers do 'espectro' (86 B): pagina 3, D300h, fora da imagem (Ajuste #97; so o player os usa; ui_static zera os niveis)
_sr_buf::	.ds	32
_sp_lvl::	.ds	24
_sp_pk::		.ds	24
_me_lvl::	.ds	3
_me_pk::		.ds	3


