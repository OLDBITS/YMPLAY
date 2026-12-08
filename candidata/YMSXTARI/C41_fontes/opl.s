; opl.s - EXP05: acesso ao YMF278B (MoonSound) para o digidrum pelo PCM (Y179).
; sdcccall(1): 1o argumento de 8 bits em A, 2o em L; retorno de 8 bits em A.
; Esperas de BUSY (bit 0 do status C4h) limitadas a 256 leituras: sem MoonSound a leitura da a FF e a espera estoura sem travar.
	.module opl
	.globl _o_wr
	.globl _o_rd
	.globl _o_fm2
	.globl _o_wait
	.globl _o_cal
	.globl _o_put6
	.globl _o_n
	.globl _o_x
	.globl _mp_buf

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

; FM banco 1 (portas C4h/C5h): D = registrador, E = valor
ow_f1:
	call	ow_wait
	ld	a,d
	out	(#0xC4),a
	call	ow_wait
	ld	a,e
	out	(#0xC5),a
	ret

; void o_wait(u8 n): DI, arma o timer 1 com n contagens (~80,7 us cada, n <= 250), espera o flag (status C4h bit 6), para o timer e EI. Sem MoonSound o status le FFh e retorna na hora.
_o_wait::
	neg
	ld	(ow_pre),a
	di
	ld	de,#0x0460		; reg 4 = 60h: mascara
	call	ow_f1
	ld	de,#0x0480		; reg 4 = 80h: zera os flags
	call	ow_f1
	ld	a,(ow_pre)
	ld	e,a
	ld	d,#2			; reg 2 = pre-ajuste do timer 1 (256 - n)
	call	ow_f1
	ld	de,#0x0480
	call	ow_f1
	ld	de,#0x0401		; reg 4 = 01h: liga o timer 1, sem mascara
	call	ow_f1
	ld	hl,#0
ow_p1:
	in	a,(#0xC4)
	bit	6,a
	jr	NZ,ow_p2
	dec	hl
	ld	a,h
	or	a,l
	jr	NZ,ow_p1
ow_p2:
	ld	de,#0x0460		; para o timer
	call	ow_f1
	ld	de,#0x0480
	call	ow_f1
	ei
	ret

; void o_put6(void): escreve _o_n bytes (<= 256) de _mp_buf, cada um xor _o_x, no registrador de onda 6 (a SRAM auto-incrementa)
_o_put6::
	ld	hl,#_mp_buf
	ld	bc,(_o_n)
	call	ow_wait
	ld	a,#6
	out	(#0x7E),a
op6l:
	call	ow_wait
	ld	a,(_o_x)
	xor	a,(hl)
	out	(#0x7F),a
	inc	hl
	dec	bc
	ld	a,b
	or	a,c
	jr	NZ,op6l
	ret


; u16 o_cal(u8 n): mede quantas contagens do timer 1 do OPL4 (~80,7 us) cabem em n quadros de video (flag F do VDP, S#0 bit 7). DI; o timer roda com 1 contagem por estouro. Retorno em DE.
_o_cal::
	ld	c,a
	di
	ld	de,#0x0460
	call	ow_f1
	ld	de,#0x0480
	call	ow_f1
	ld	de,#0x02FF		; reg 2 = FFh: estouro a cada contagem
	call	ow_f1
	ld	de,#0x0480
	call	ow_f1
	ld	hl,#0
oc_w0:	in	a,(#0x99)		; espera uma borda de quadro (S#0 bit 7)
	rlca
	jr	NC,oc_w0
	ld	de,#0x0401		; liga o timer 1
	call	ow_f1
oc_l:	in	a,(#0xC4)
	bit	6,a
	jr	Z,oc_n
	inc	hl
	ld	de,#0x04E1		; reg 4 = E1h: zera os flags e mantem o timer
	call	ow_f1
oc_n:	in	a,(#0x99)
	rlca
	jr	NC,oc_l
	dec	c
	jr	NZ,oc_l
	ld	de,#0x0460
	call	ow_f1
	ld	de,#0x0480
	call	ow_f1
	ex	de,hl
	ei
	ret
	.area	_DATA
ow_pre:	.ds	1
_o_n::	.ds	2
_o_x::	.ds	1
