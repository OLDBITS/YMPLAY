; ovy.s - tabela de saltos do overlay do YMT (primeiro objeto da ligacao: fica em C000h). ymsxtari.c chama por ponteiro (eng.h: PCMY_OPEN/FRAME/RESET).
	.module ovy
	.globl _pcmy_open
	.globl _pcmy_frame
	.globl _pcmy_reset
	.area _CODE
	jp	_pcmy_open
	jp	_pcmy_frame
	jp	_pcmy_reset