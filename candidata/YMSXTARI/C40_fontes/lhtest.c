/* LHTEST - V2.2: descompacta um .ym LHA (lh5, cabecalho nivel 0) para segmentos da mapper, confere o CRC16 do
   cabecalho relendo os segmentos, e mede o tempo. Programa de teste do descompactador (src\lh5.c). Mensagens em ingles.
   Decisoes: AJUSTES.TXT (Y09, Y12). */

#include "dosio.h"
#include "lh5.h"

extern u8 mp_init(void);
extern u8 mp_alloc(void);
extern void mp_free(u8 seg);
extern void mp_rd(void);
extern void mp_wrs(void);
extern volatile u8 mp_tot, mp_free_n, mp_err, mp_seg;
extern volatile u16 mp_off, mp_n, mp_src;
extern u8 mp_buf[256];

volatile __at (0xFC9E) u16 JIFFY;
volatile __at (0xFFE8) u8 RG9SAV;
__at (0x005C) u8 fcb[36];

static u8 segtab[255];
static u8 nsegs;
static u8 inbuf[128];
static u16 inpos;
static u32 inrem;
static u32 outpos;

u8 lh5_in(void)
{
	if (inrem == 0) return 0;
	if (inpos == 128) { bdos(0x14, 0x5C); inpos = 0; }
	inrem--;
	return inbuf[inpos++];
}

/* grava a saida nos segmentos, em pedacos que nao cruzam bloco de 256 B nem fronteira de segmento */
void lh5_out(const u8 *p, u16 n)
{
	while (n) {
		u16 off = (u16)outpos & 0x3FFF;
		u16 ch = 256 - (off & 255);
		if (ch > n) ch = n;
		mp_seg = segtab[(u16)(outpos >> 14)]; mp_off = off; mp_n = ch; mp_src = (u16)p;
		mp_wrs();
		p += ch; n -= ch; outpos += ch;
	}
}

static u16 crc_tab[256];
static void crc_init(void)
{
	u16 n, c; u8 b;
	for (n = 0; n < 256; n++) {
		c = n;
		for (b = 0; b < 8; b++) c = (c & 1) ? (u16)((c >> 1) ^ 0xA001) : (u16)(c >> 1);
		crc_tab[n] = c;
	}
}

static void puthex16(u16 v)
{
	u8 i, d;
	for (i = 0; i < 4; i++) { d = (u8)(v >> 12); putch(d < 10 ? '0' + d : 'A' + d - 10); v <<= 4; }
}

static u16 jif(void)
{
	u16 a = JIFFY, b;
	while ((b = JIFFY) != a) a = b;
	return a;
}

static void fail(const char *m) { puts_(m); crlf(); }

/* tempo em decimos de segundo -> "s.d" */
static void put_tenths(u32 t) { putu(t / 10); putch('.'); putu(t % 10); }

static u8 run(void)
{
	u8 i, hz, here;
	u32 fsize, orig, packed, hs, nl, off, pos;
	u16 crc_h, crc, t0, t1, t2, blk, nblk;
	u8 r;

	puts_("LHTEST V2.2 - lh5 decoder test (data in mapper)"); crlf();
	if (fcb[1] == ' ') { puts_("Usage: LHTEST file.ym"); crlf(); return 1; }
	if ((u16)&here < 0xC000 || (u16)(mp_buf + 256) >= 0x7F00) { fail("Memory layout unexpected."); return 1; }
	if (!mp_init()) { fail("Needs MSX-DOS 2 with mapper."); return 1; }
	if (bdos(0x0F, 0x5C) != 0) { fail("Cannot open file."); return 1; }
	fsize = ((u32)fcb[19] << 24) | ((u32)fcb[18] << 16) | ((u32)fcb[17] << 8) | fcb[16];
	fcb[0x20] = 0;
	bdos(0x1A, (u16)inbuf);
	if (bdos(0x14, 0x5C) != 0) { bdos(0x10, 0x5C); fail("Cannot read file."); return 1; }

	if (inbuf[2] != '-' || inbuf[3] != 'l' || inbuf[4] != 'h' || inbuf[5] != '5' || inbuf[6] != '-') {
		bdos(0x10, 0x5C); fail("Not an lh5 archive."); return 1;
	}
	nl = inbuf[21];
	if (inbuf[20] != 0 || 24 + nl > 120) { bdos(0x10, 0x5C); fail("Unsupported LHA header (level 0 only)."); return 1; }
	packed = ((u32)inbuf[10] << 24) | ((u32)inbuf[9] << 16) | ((u32)inbuf[8] << 8) | inbuf[7];
	orig = ((u32)inbuf[14] << 24) | ((u32)inbuf[13] << 16) | ((u32)inbuf[12] << 8) | inbuf[11];
	crc_h = ((u16)inbuf[23 + nl] << 8) | inbuf[22 + nl];
	hs = inbuf[0] + 2UL;
	/* cabecalho com campos trocados por 'xx' (78h) em alguns arquivos: usa 24+nome e o resto do arquivo */
	if (hs < 24 + nl || hs > 28 + nl) { hs = 24 + nl; packed = fsize - hs; }
	if (hs + packed > fsize) packed = fsize - hs;
	off = hs;

	puts_("Original "); putu(orig); puts_(" B, packed "); putu(packed); puts_(" B, header CRC16 "); puthex16(crc_h); crlf();
	nsegs = (u8)((orig + 16383UL) >> 14);
	if (orig == 0 || orig > 255UL * 16384UL || nsegs > mp_free_n) {
		bdos(0x10, 0x5C);
		puts_("Needs "); putu((orig + 16383UL) >> 14); puts_(" segments, only "); putu(mp_free_n); puts_(" free."); crlf();
		return 1;
	}
	for (i = 0; i < nsegs; i++) {
		segtab[i] = mp_alloc();
		if (mp_err) { nsegs = i; bdos(0x10, 0x5C); fail("Segment allocation failed."); return 1; }
	}

	inpos = (u16)off; inrem = packed; outpos = 0;
	hz = (RG9SAV & 2) ? 50 : 60;
	t0 = jif();
	r = lh5_decode(orig);
	t1 = jif();
	bdos(0x10, 0x5C);
	if (r) { fail("Invalid compressed stream."); }
	if (outpos != orig) { puts_("Output "); putu(outpos); puts_(" B, expected "); putu(orig); crlf(); }

	/* confere relendo os segmentos */
	crc_init();
	crc = 0; pos = 0;
	nblk = (u16)((orig + 255UL) >> 8);
	for (blk = 0; blk < nblk; blk++) {
		u16 n = 256, k;
		if (blk == nblk - 1 && (orig & 255)) n = (u16)(orig & 255);
		mp_seg = segtab[blk >> 6]; mp_off = (u16)(blk & 63) << 8; mp_n = n;
		mp_rd();
		for (k = 0; k < n; k++) crc = (u16)(crc_tab[(crc ^ mp_buf[k]) & 0xFF] ^ (crc >> 8));
	}
	t2 = jif();

	puts_("Decode+write: "); put_tenths((u32)(u16)(t1 - t0) * 10UL / hz); puts_(" s at "); putu(hz); puts_(" Hz  ("); putu((u16)(t1 - t0)); puts_(" jiffies)"); crlf();
	puts_("Speed: "); putu(orig * hz / ((u32)(u16)(t1 - t0) + 1) / 1024); puts_(" KB/s unpacked"); crlf();
	puts_("Readback+CRC: "); put_tenths((u32)(u16)(t2 - t1) * 10UL / hz); puts_(" s"); crlf();
	puts_("CRC16 computed "); puthex16(crc); puts_(", expected "); puthex16(crc_h); crlf();
	if (r == 0 && outpos == orig && crc == crc_h) { puts_("RESULT: PASS"); crlf(); return 0; }
	puts_("RESULT: FAIL"); crlf();
	return 1;
}

int main(void)
{
	u8 r = run(), i;
	for (i = 0; i < nsegs; i++) mp_free(segtab[i]);
	return r;
}
