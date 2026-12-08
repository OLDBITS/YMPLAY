/* MPTEST - teste da camada de mapper do YMPLAY V2.0 (mapper.s). Mensagens em ingles.
   Reserva todos os segmentos livres, grava um padrao em cada bloco de 256 B de cada segmento,
   le tudo de volta, confere a pagina 2 e mede o tempo das copias. Decisoes: AJUSTES.TXT (Y09, Y10). */

#include "dosio.h"

extern u8 mp_init(void);
extern u8 mp_alloc(void);
extern void mp_free(u8 seg);
extern u8 mp_get2(void);
extern void mp_rd(void);
extern void mp_wr(void);
extern volatile u8 mp_tot, mp_free_n, mp_err, mp_seg;
extern volatile u16 mp_off, mp_n;
extern u8 mp_buf[256];

volatile __at (0xFC9E) u16 JIFFY;
volatile __at (0xFFE8) u8 RG9SAV;

static u8 segs[256];
static u16 errors;
static u8 bad_seg, bad_blk, bad_i, bad_got, bad_exp;

static u8 pat(u8 seg, u8 blk, u8 i) { return (u8)(seg * 37u + blk * 11u + i * 7u + 1u); }

static void wblk(u8 seg, u8 blk)
{
	u8 i = 0;
	do { mp_buf[i] = pat(seg, blk, i); } while (++i);
	mp_seg = seg; mp_off = (u16)blk << 8; mp_n = 256;
	mp_wr();
}

static void vblk(u8 seg, u8 blk)
{
	u8 i = 0;
	do { mp_buf[i] = 0xA5; } while (++i);   /* garante que mp_rd realmente reescreve */
	mp_seg = seg; mp_off = (u16)blk << 8; mp_n = 256;
	mp_rd();
	i = 0;
	do {
		if (mp_buf[i] != pat(seg, blk, i)) {
			if (!errors) { bad_seg = seg; bad_blk = blk; bad_i = i; bad_got = mp_buf[i]; bad_exp = pat(seg, blk, i); }
			errors++;
			return;
		}
	} while (++i);
}

static void line(const char *a, u32 v, const char *b) { puts_(a); putu(v); puts_(b); crlf(); }

int main(void)
{
	u8 n = 0, i, k, seg2a, seg2b, free0, hz;
	u16 t0, t1, calls;
	u32 jifs, c100;
	u8 here;

	puts_("MPTEST - mapper layer test (YMPLAY V2.0)"); crlf();
	if (!mp_init()) { puts_("RESULT: FAIL - needs MSX-DOS 2 with mapper"); crlf(); return 1; }
	free0 = mp_free_n;
	puts_("Mapper: total "); putu(mp_tot); puts_(" seg, free "); putu(free0); puts_(" seg (16 KB each)"); crlf();
	puts_("mp_buf at "); putu((u16)mp_buf); puts_(", stack near "); putu((u16)&here); crlf();

	while (n < 255) {
		u8 s = mp_alloc();
		if (mp_err) break;
		segs[n++] = s;
	}
	line("Allocated ", n, " segments");
	if (n != free0) { puts_("note: allocated != reported free"); crlf(); errors++; }
	for (i = 0; i < n; i++)
		for (k = i + 1; k < n; k++)
			if (segs[i] == segs[k]) { puts_("duplicate segment number!"); crlf(); errors++; }

	hz = (RG9SAV & 2) ? 50 : 60;
	seg2a = mp_get2();
	t0 = JIFFY;
	for (i = 0; i < n; i++) { k = 0; do { wblk(segs[i], k); } while (++k < 64); }
	for (i = 0; i < n; i++) { k = 0; do { vblk(segs[i], k); } while (++k < 64); }
	t1 = JIFFY;
	seg2b = mp_get2();

	/* bloco curto no fim do segmento: 128 B em 3F80h */
	if (n) {
		u8 j;
		for (j = 0; j < 128; j++) mp_buf[j] = (u8)(j ^ 0x5A);
		mp_seg = segs[n - 1]; mp_off = 0x3F80; mp_n = 128; mp_wr();
		for (j = 0; j < 128; j++) mp_buf[j] = 0;
		mp_rd();
		for (j = 0; j < 128; j++) if (mp_buf[j] != (u8)(j ^ 0x5A)) { errors++; break; }
	}

	jifs = (u16)(t1 - t0);
	calls = (u16)n * 128;
	line("Blocks written+read: ", (u32)n * 64, " per direction (256 B each)");
	puts_("Time: "); putu(jifs); puts_(" jiffies at "); putu(hz); puts_(" Hz"); crlf();
	if (calls) {
		c100 = jifs * (100000UL / hz) / calls;     /* centesimos de ms por copia de 256 B */
		puts_("Per block incl. pattern code: "); putu(c100 / 100); putch('.'); if (c100 % 100 < 10) putch('0'); putu(c100 % 100); puts_(" ms"); crlf();
	}

	/* custo so da copia pela mapper: 1000 leituras e 1000 escritas de 256 B, sem gerar nem conferir padrao */
	if (n) {
		u16 c;
		mp_seg = segs[0]; mp_off = 0; mp_n = 256;
		t0 = JIFFY; for (c = 0; c < 1000; c++) mp_rd(); t1 = JIFFY;
		c100 = (u16)(t1 - t0) * (100000UL / hz) / 1000;
		puts_("Copy only, mp_rd 256 B: "); putu(c100 / 100); putch('.'); if (c100 % 100 < 10) putch('0'); putu(c100 % 100); puts_(" ms"); crlf();
		t0 = JIFFY; for (c = 0; c < 1000; c++) mp_wr(); t1 = JIFFY;
		c100 = (u16)(t1 - t0) * (100000UL / hz) / 1000;
		puts_("Copy only, mp_wr 256 B: "); putu(c100 / 100); putch('.'); if (c100 % 100 < 10) putch('0'); putu(c100 % 100); puts_(" ms"); crlf();
	}
	puts_("Page 2 segment before/after: "); putu(seg2a); puts_(" / "); putu(seg2b); crlf();
	if (seg2a != seg2b) errors++;

	for (i = 0; i < n; i++) mp_free(segs[i]);
	mp_init();
	puts_("Free after release: "); putu(mp_free_n); puts_(" (was "); putu(free0); puts_(")"); crlf();
	if (mp_free_n != free0) errors++;

	if (errors) {
		puts_("first bad: seg "); putu(bad_seg); puts_(" blk "); putu(bad_blk); puts_(" i "); putu(bad_i);
		puts_(" got "); putu(bad_got); puts_(" exp "); putu(bad_exp); crlf();
		puts_("RESULT: FAIL, errors "); putu(errors); crlf();
		return 1;
	}
	puts_("RESULT: PASS"); crlf();
	return 0;
}
