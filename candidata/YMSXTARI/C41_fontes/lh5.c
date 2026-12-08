/* lh5.c - descompactador LHA lh5, portavel (gcc no PC / SDCC no Z80). Ver lh5.h.
   Estrutura = teste\lh5ref.py (conferido pelo CRC16 do cabecalho LHA em arquivos reais).
   Janela de 8 KB; codigos de Huffman por bloco: tabela de comprimentos (NT), literais+comprimentos (NC) e posicoes (NP). */

#include "lh5.h"

#define DICBIT   13
#define DICSIZ   (1u << DICBIT)
#define MAXMATCH 256
#define THRESHOLD 3
#define NC       (255 + MAXMATCH + 2 - THRESHOLD)   /* 510 */
#define NP       (DICBIT + 1)                       /* 14 */
#define NT       19
#define PBIT     4
#define TBIT     5
#define CBIT     9

/* bits da tabela de consulta dos literais; 12 = padrao do formato (tabela de 8 KB). Menor = menos RAM, mais passos na arvore. */
#ifndef LH5_CTB
#define LH5_CTB  12
#endif

u8  lh5_dtext[DICSIZ];   /* janela de 8 KB; depois de descompactar, o tocador a reutiliza como buffer das amostras de digidrum */
u16 lh5_left[2 * NC - 1];   /* arvore de Huffman: so durante a descompactacao; depois o tocador a reutiliza (buffers dos cursores) */
#ifdef LH5_P3
/* YMSXTARI: as tabelas que so existem durante a descompactacao ficam na PAGINA 3 (C000h..D007h, TPA livre abaixo da pilha), FORA da imagem
   do programa, que tem de terminar abaixo de 7F00h (a pagina 2 e a janela da mapper). */
#define P3_CT  0xC000u
#define P3_RT  (P3_CT + 2u * (1u << LH5_CTB))
#define P3_CL  (P3_RT + 2u * (2 * NC - 1))
#define P3_PT  (P3_CL + NC)
#define P3_PL  (P3_PT + 512u)
#define c_table  ((u16 *)P3_CT)       /* ponteiros constantes (um __at tornaria os acessos volatile: codigo pior) */
#define right    ((u16 *)P3_RT)
#define c_len    ((u8 *)P3_CL)
#define pt_table ((u16 *)P3_PT)
#define pt_len   ((u8 *)P3_PL)
#else
static u16 right[2 * NC - 1];
static u8  c_len[NC], pt_len[NT];
static u16 c_table[1u << LH5_CTB], pt_table[256];
#endif

u16 bitbuf;                       /* globais: lh5fast.s (Y253) */
u8  subbitbuf, bitcount;
u16 blocksize;                 /* global: lh5fast.s */
#if defined(LH5_ASM) && LH5_CTB == 9
#define LH5_ASMLIT
u16 lf_loc, lf_ctab, lf_clen;    /* lh5fast.s (Y253): corrida de literais em assembly */
u32 lf_count, lf_orig;
extern void lh5_lits(void);
#endif
static u8  err;
u8 lh5_abort;                /* o chamador poe 1 (em lh5_out) para interromper a descompactacao (Ajuste #25) */
static u32 total, flushed;

#ifdef LH5_ASM
extern void fillbuf(u8 n);          /* lh5fast.s */
#else
static void fillbuf(u8 n)
{
	bitbuf = (u16)(bitbuf << n);
	while (n > bitcount) {
		n = (u8)(n - bitcount);
		bitbuf |= (u16)((u16)subbitbuf << n);
		subbitbuf = lh5_in();
		bitcount = 8;
	}
	bitcount = (u8)(bitcount - n);
	bitbuf |= (u16)(subbitbuf >> bitcount);
}
#endif

static u16 getbits(u8 n)
{
	u16 x;
	if (n == 0) return 0;
	x = (u16)(bitbuf >> (16 - n));
	fillbuf(n);
	return x;
}

/* tabela de consulta de tablebits bits + arvore (lh5_left/right) para os codigos mais longos. 1 = tabela invalida */
static u8 make_table(u16 nchar, const u8 *bitlen, u8 tablebits, u16 *table)
{
	u16 count[17], weight[17], start[18], *p;
	u16 i, k, len, ch, jutbits, avail, nextcode, mask;

	for (i = 1; i <= 16; i++) count[i] = 0;
	for (i = 0; i < nchar; i++) count[bitlen[i]]++;
	start[1] = 0;
	for (i = 1; i <= 16; i++) start[i + 1] = (u16)(start[i] + (u16)(count[i] << (16 - i)));
	if (start[17] != 0) return 1;
	jutbits = (u16)(16 - tablebits);
	for (i = 1; i <= tablebits; i++) {
		start[i] >>= jutbits;
		weight[i] = (u16)(1u << (tablebits - i));
	}
	while (i <= 16) {
		weight[i] = (u16)(1u << (16 - i));
		i++;
	}
	i = (u16)(start[tablebits + 1] >> jutbits);
	if (i != 0) {
		k = (u16)(1u << tablebits);
		while (i != k) table[i++] = 0;
	}
	avail = nchar;
	mask = (u16)(1u << (15 - tablebits));
	for (ch = 0; ch < nchar; ch++) {
		len = bitlen[ch];
		if (len == 0) continue;
		nextcode = (u16)(start[len] + weight[len]);
		if (len <= tablebits) {
			for (i = start[len]; i < nextcode; i++) table[i] = ch;
		} else {
			k = start[len];
			p = &table[k >> jutbits];
			i = (u16)(len - tablebits);
			while (i != 0) {
				if (*p == 0) {
					right[avail] = lh5_left[avail] = 0;
					*p = avail++;
				}
				if (k & mask) p = &right[*p]; else p = &lh5_left[*p];
				k = (u16)(k << 1);
				i--;
			}
			*p = ch;
		}
		start[len] = nextcode;
	}
	return 0;
}

/* tabela de comprimentos dos codigos (NT) ou de posicoes (NP) */
static void read_pt_len(u16 nn, u8 nbit, short i_special)
{
	u16 i, n, c, mask;

	n = getbits(nbit);
	if (n == 0) {
		c = getbits(nbit);
		for (i = 0; i < nn; i++) pt_len[i] = 0;
		for (i = 0; i < 256; i++) pt_table[i] = c;
		return;
	}
	if (n > nn) { err = 1; return; }
	i = 0;
	while (i < n) {
		c = (u16)(bitbuf >> 13);
		if (c == 7) {
			mask = 1u << 12;
			while (bitbuf & mask) {
				mask >>= 1;
				c++;
			}
		}
		fillbuf((u8)(c < 7 ? 3 : c - 3));
		pt_len[i++] = (u8)c;
		if ((short)i == i_special) {
			c = getbits(2);
			while (c > 0 && i < nn) {
				pt_len[i++] = 0;
				c--;
			}
		}
	}
	while (i < nn) pt_len[i++] = 0;
	if (make_table(nn, pt_len, 8, pt_table)) err = 1;
}

/* comprimentos dos codigos de literais+comprimentos (NC), codificados com a tabela de NT */
static void read_c_len(void)
{
	u16 i, n, c, mask;

	n = getbits(CBIT);
	if (n == 0) {
		c = getbits(CBIT);
		for (i = 0; i < NC; i++) c_len[i] = 0;
		for (i = 0; i < (1u << LH5_CTB); i++) c_table[i] = c;
		return;
	}
	if (n > NC) { err = 1; return; }
	i = 0;
	while (i < n) {
		c = pt_table[bitbuf >> 8];
		if (c >= NT) {
			mask = 1u << 7;
			do {
				c = (bitbuf & mask) ? right[c] : lh5_left[c];
				mask >>= 1;
			} while (c >= NT);
		}
		fillbuf(pt_len[c]);
		if (c <= 2) {
			if (c == 0) c = 1;
			else if (c == 1) c = (u16)(getbits(4) + 3);
			else c = (u16)(getbits(CBIT) + 20);
			while (c > 0 && i < NC) {
				c_len[i++] = 0;
				c--;
			}
		} else {
			c_len[i++] = (u8)(c - 2);
		}
	}
	while (i < NC) c_len[i++] = 0;
	if (make_table(NC, c_len, LH5_CTB, c_table)) err = 1;
}

static u16 decode_c(void)
{
	u16 j, mask;

	if (blocksize == 0) {
		blocksize = getbits(16);
		read_pt_len(NT, TBIT, 3);
		if (err) return 0;
		read_c_len();
		if (err) return 0;
		read_pt_len(NP, PBIT, -1);
		if (err) return 0;
	}
	blocksize--;
	j = c_table[bitbuf >> (16 - LH5_CTB)];
	if (j < NC) {
		fillbuf(c_len[j]);
	} else {
		fillbuf(LH5_CTB);
		mask = 1u << 15;
		do {
			j = (bitbuf & mask) ? right[j] : lh5_left[j];
			mask >>= 1;
		} while (j >= NC);
		fillbuf((u8)(c_len[j] - LH5_CTB));
	}
	return j;
}

static u16 decode_p(void)
{
	u16 j, mask;

	j = pt_table[bitbuf >> 8];
	if (j < NP) {
		fillbuf(pt_len[j]);
	} else {
		fillbuf(8);
		mask = 1u << 15;
		do {
			j = (bitbuf & mask) ? right[j] : lh5_left[j];
			mask >>= 1;
		} while (j >= NP);
		fillbuf((u8)(pt_len[j] - 8));
	}
	if (j != 0) j = (u16)((1u << (j - 1)) + getbits((u8)(j - 1)));
	return j;
}

/* entrega n bytes da janela ao chamador, sem passar de total */
static void flush(u16 n)
{
	u32 rest = total - flushed;
	if (n > rest) n = (u16)rest;
	if (n) lh5_out(lh5_dtext, n);
	flushed += n;
}

u8 lh5_decode(u32 origsize)
{
	u16 loc = 0, c, r, i;
	u32 count = 0;

	total = origsize; flushed = 0; err = 0;
	bitbuf = 0; subbitbuf = 0; bitcount = 0; blocksize = 0;
	fillbuf(16);
#ifdef LH5_ASMLIT
	lf_ctab = (u16)c_table; lf_clen = (u16)c_len; lf_orig = origsize;
#endif
	while (count < origsize) {
		if (lh5_abort) return 1;
#ifdef LH5_ASMLIT
		lf_loc = loc; lf_count = count;
		lh5_lits();
		loc = lf_loc; count = lf_count;
		if (loc == DICSIZ) { flush(DICSIZ); loc = 0; if (lh5_abort) return 1; }
		if (count >= origsize) break;
#endif
		c = decode_c();
		if (err) return 1;
		if (c <= 255) {
			lh5_dtext[loc++] = (u8)c;
			count++;
			if (loc == DICSIZ) { flush(DICSIZ); loc = 0; if (lh5_abort) return 1; }
		} else {
			r = (u16)(c - (256 - THRESHOLD));
			i = (u16)((loc - decode_p() - 1) & (DICSIZ - 1));
			count += r;
			while (r--) {
				lh5_dtext[loc++] = lh5_dtext[i];
				i = (u16)((i + 1) & (DICSIZ - 1));
				if (loc == DICSIZ) { flush(DICSIZ); loc = 0; if (lh5_abort) return 1; }
			}
		}
	}
	if (loc != 0) flush(loc);
	return 0;
}
