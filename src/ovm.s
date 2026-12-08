; ovm.s - tabela de saltos do overlay do MIX1 (primeiro objeto da ligacao: fica em C000h). ymsxtari.c chama por ponteiro (eng.h: PCMM_*).
	.module ovm
	.globl _pcmm_open
	.globl _pcmm_frame
	.globl _pcmm_begin
	.globl _pcmm_resume
	.area _CODE
	jp	_pcmm_open
	jp	_pcmm_frame
	jp	_pcmm_begin
	jp	_pcmm_resume