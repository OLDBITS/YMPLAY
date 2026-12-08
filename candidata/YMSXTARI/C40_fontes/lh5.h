/* lh5.h - descompactador LHA lh5 (janela de 8 KB), portavel: gcc no PC (harness de teste) e SDCC no Z80.
   Tipos de largura fixa; nada depende do tamanho de int. Algoritmo conferido contra o CRC16 do cabecalho LHA
   (teste\lh5ref.py, mesma estrutura). O chamador fornece a entrada e recebe a saida por duas funcoes. */
#ifndef LH5_H
#define LH5_H

#ifndef LH5_TYPES
#define LH5_TYPES
typedef unsigned char u8;
#ifdef __SDCC
typedef unsigned int u16;
#else
typedef unsigned short u16;
#endif
typedef unsigned long u32;
#endif

/* Entrada: proximo byte do fluxo compactado (0 depois do fim). */
extern u8 lh5_in(void);
/* Saida: n bytes (n <= 8192) em sequencia; chamada com a janela, nunca com dois blocos fora de ordem. */
extern void lh5_out(const u8 *p, u16 n);

/* Pedido de interrupcao: o chamador (tipicamente dentro de lh5_out) poe 1; lh5_decode devolve 1 na proxima volta da janela. */
extern u8 lh5_abort;

/* Descompacta ate produzir origsize bytes. Devolve 0 = ok, outro valor = fluxo invalido. */
extern u8 lh5_decode(u32 origsize);

#endif
