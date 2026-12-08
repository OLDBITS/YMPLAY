/* memtest.c - mede o limite do TPA (endereco em 0006h) e onde fica a pilha no MSX-DOS 2/Nextor. */
#include "dosio.h"
static void hex16(u16 v) { u8 i, d; for (i = 0; i < 4; i++) { d = (u8)(v >> 12); putch(d < 10 ? '0' + d : 'A' + d - 10); v <<= 4; } }
int main(void)
{
	u8 here;
	puts_("0006h=");  hex16(*(u16 *)6); crlf();
	puts_("local @");  hex16((u16)&here); crlf();
	puts_("0001h=");  hex16(*(u16 *)1); crlf();
	return 0;
}
