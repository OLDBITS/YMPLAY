/* dosio.h - saida no console e chamadas do MSX-DOS comuns aos programas de teste do YMPLAY (V2). */
#ifndef DOSIO_H
#define DOSIO_H

#ifndef LH5_TYPES            /* mesmos nomes de tipo de lh5.h */
#define LH5_TYPES
typedef unsigned char u8;
#ifdef __SDCC
typedef unsigned int u16;        /* unsigned short seria promovido a int com sinal pelo SDCC: codigo pior (medido na V2.3) */
#else
typedef unsigned short u16;
#endif
typedef unsigned long u32;
#endif

static u8 bdos(u8 fn, u16 de) __naked
{
	(void)fn; (void)de;
	__asm
	push ix
	push iy
	ld c, a
	call 5
	pop iy
	pop ix
	ret
	__endasm;
}

static void putch(u8 c)  { bdos(2, c); }
static void puts_(const char *s) { while (*s) putch(*s++); }
static void crlf(void)   { putch(13); putch(10); }
#ifndef DOSIO_NOPUTU
static void putu(u32 v)
{
	char t[11]; u8 i = 0;
	do { t[i++] = '0' + (u8)(v % 10); v /= 10; } while (v);
	while (i) putch(t[--i]);
}
#endif

#endif
