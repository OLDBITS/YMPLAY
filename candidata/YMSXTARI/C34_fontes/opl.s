; opl.s - EXP05: acesso ao YMF278B (MoonSound) para o digidrum pelo PCM (Y179).
; sdcccall(1): 1o argumento de 8 bits em A, 2o em L; retorno de 8 bits em A.
; Esperas de BUSY (bit 0 do status C4h) limitadas a 256 leituras: sem MoonSound a leitura da a FF e a espera estoura sem travar.
	.module opl
	.globl _o_wr
	.globl _o_rd
	.globl _o_fm2

	.area _CODE

; espera BUSY zerar (usa A e B)
ow_wait:
	ld	b,#0
ow_w1:	in	a,(#0xC4)
	rrca
	ret	NC
	djnz	ow_w1
	ret

; void o_wr(u8 reg, u8 val): registrador de onda (portas 7Eh/7Fh)
_o_wr::
	ld	c,a
	call	ow_wait
	ld	a,c
	out	(#0x7E),a
	call	ow_wait
	ld	a,l
	out	(#0x7F),a
	ret

; u8 o_rd(u8 reg)
_o_rd::
	ld	c,a
	call	ow_wait
	ld	a,c
	out	(#0x7E),a
	call	ow_wait
	in	a,(#0x7F)
	ret

; void o_fm2(u8 reg, u8 val): FM banco 2 (portas C6h/C7h); reg 5 = 3 liga a parte de onda
_o_fm2::
	ld	c,a
	call	ow_wait
	ld	a,c
	out	(#0xC6),a
	call	ow_wait
	ld	a,l
	out	(#0xC7),a
	call	ow_wait
	ret
