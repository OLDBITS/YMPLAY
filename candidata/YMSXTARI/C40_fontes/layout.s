; layout.s - so no layout novo do YMSXTARI: inicio e tamanho do codigo, para o teste de limite em main() (o assembler nao soma dois simbolos externos: a soma e feita em C)
	.module layout
	.globl s__CODE
	.globl l__CODE
	.globl _code_s
	.globl _code_l
	.area _MPC
_code_s::	.dw	s__CODE
_code_l::	.dw	l__CODE
