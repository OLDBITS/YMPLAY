/* YMPLAY V1 - tocador de .ym (YM6 sem compactacao, sem efeitos) para MSX2, PSG interno.
   SDCC 4.6.4, .COM. Mensagens em ingles. Decisoes: AJUSTES.TXT (Y04..Y06). */

typedef unsigned char u8;
typedef unsigned int u16;
typedef unsigned long u32;

__sfr __at (0xA0) PSG_A;
__sfr __at (0xA1) PSG_D;
volatile __at (0xFC9E) u16 JIFFY;
volatile __at (0xFFE8) u8 RG9SAV;   /* espelho do R9 do VDP: bit 1 = 50 Hz */
__at (0x005C) u8 fcb[36];

#define BUFSZ 40000u
__at (0x2000) u8 buf[BUFSZ + 128];   /* absoluto: fora do .COM; codigo+dados terminam bem antes de 2000h */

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
static void putu(u32 v)
{
	char t[11]; u8 i = 0;
	do { t[i++] = '0' + (u8)(v % 10); v /= 10; } while (v);
	while (i) putch(t[--i]);
}
/* texto vindo do arquivo: so ASCII imprimivel */
static void putstr_file(const u8 *s)
{
	u8 c;
	while ((c = *s++) != 0) putch((c >= 32 && c < 127) ? c : '?');
}

static u16 be16(const u8 *p) { return ((u16)p[0] << 8) | p[1]; }
static u32 be32(const u8 *p)
{
	return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3];
}

static void psg(u8 reg, u8 v) { PSG_A = reg; PSG_D = v; }

/* reescala de periodo: P_msx = P_ym * 1789773 / clock, em ponto fixo q.16 */
static u8  ratio_q;
static u16 ratio_f;
static void ratio_init(u32 clock)
{
	u32 rem; u8 i;
	ratio_q = (u8)(1789773UL / clock);
	rem = 1789773UL % clock;
	ratio_f = 0;
	for (i = 0; i < 16; i++) {
		rem <<= 1; ratio_f <<= 1;
		if (rem >= clock) { rem -= clock; ratio_f |= 1; }
	}
}
static u16 scale(u16 p)
{
	u32 t = (u32)p * ratio_f + 0x8000UL;
	u32 r = t >> 16;
	if (ratio_q) r += (u32)p * ratio_q;
	return (r > 0xFFFFUL) ? 0xFFFF : (u16)r;
}

static void wtone(u8 ch, u8 lo, u8 hi)
{
	u16 p = scale(((u16)(hi & 15) << 8) | lo);
	if (p > 4095) p = 4095;
	psg(ch << 1, (u8)p);
	psg((ch << 1) + 1, (u8)(p >> 8));
}

static const u8 *data;
static u16 nf16;

static void play_frame(u16 f)
{
	u8 r[14]; u8 i; u16 n;
	const u8 *p = data + f;
	for (i = 0; i < 14; i++) { r[i] = *p; p += nf16; }
	wtone(0, r[0], r[1]);
	wtone(1, r[2], r[3]);
	wtone(2, r[4], r[5]);
	n = scale(r[6] & 31); if (n > 31) n = 31;
	psg(6, (u8)n);
	psg(7, (r[7] & 0x3F) | 0x80);   /* bit 7 = 1, bit 6 = 0: portas do MSX */
	psg(8, r[8] & 0x1F);
	psg(9, r[9] & 0x1F);
	psg(10, r[10] & 0x1F);
	n = scale(((u16)r[12] << 8) | r[11]);   /* ordem do hardware: r11 fino, r12 grosso */
	psg(11, (u8)n);
	psg(12, (u8)(n >> 8));
	if (r[13] != 0xFF) psg(13, r[13] & 0x0F);
}

static void silence(void)
{
	psg(8, 0); psg(9, 0); psg(10, 0);
	psg(7, 0xB8);
}

static u16 jif(void)
{
	u16 a = JIFFY, b;
	while ((b = JIFFY) != a) a = b;
	return a;
}

static void fail(const char *m) { puts_(m); crlf(); }

int main(void)
{
	u8 *cl = (u8 *)0x81;
	u8 cln = *(u8 *)0x80;
	u8 i, vdp;
	u16 off, loaded, lim, rate, last, now, adv, f, loopf, nframes16;
	u32 nf, attr, clock, loopf32, dpos;
	u16 nd, skip, p;
	u8 force = 0;

	/* /50 ou /60 na linha de comando (le antes de o DOS usar o DMA) */
	for (i = 0; i + 2 < cln; i++)
		if (cl[i] == '/' && cl[i + 2] == '0') {
			if (cl[i + 1] == '5') force = 50;
			else if (cl[i + 1] == '6') force = 60;
		}

	puts_("YMPLAY V1 - YM6 player for MSX2 (internal PSG)"); crlf();
	if (fcb[1] == ' ') {
		puts_("Usage: YMPLAY file.ym [/50|/60]"); crlf();
		return 1;
	}

	lim = *(u16 *)6 - 0x200;
	if ((u16)(buf + BUFSZ + 128) > lim) {
		fail("Not enough free memory for the 40000-byte buffer.");
		return 1;
	}

	if (bdos(0x0F, 0x5C) != 0) { fail("Cannot open file."); return 1; }
	fcb[0x20] = 0;
	off = 0;
	while (off < BUFSZ) {
		bdos(0x1A, (u16)(buf + off));
		if (bdos(0x14, 0x5C) != 0) break;
		off += 128;
	}
	bdos(0x10, 0x5C);
	loaded = off;
	bdos(0x1A, 0x80);

	if (loaded < 40) { fail("File too short."); return 1; }
	if (buf[2] == '-' && buf[3] == 'l' && buf[4] == 'h') {
		fail("LHA-packed file: V1 reads only unpacked YM6 (packed files come in V2).");
		return 1;
	}
	{
		static const char magic[] = "YM6!LeOnArD!";
		for (i = 0; i < 12; i++)
			if (buf[i] != (u8)magic[i]) { fail("Not a YM6 file."); return 1; }
	}
	nf = be32(buf + 12); attr = be32(buf + 16); nd = be16(buf + 20);
	clock = be32(buf + 22); rate = be16(buf + 26); loopf32 = be32(buf + 28);
	skip = be16(buf + 32);
	if (clock == 0 || rate == 0 || nf == 0) { fail("Bad header."); return 1; }
	if (!(attr & 1)) { fail("Non-interleaved YM6 not supported in V1."); return 1; }

	dpos = 34UL + skip;
	while (nd--) {
		if (dpos + 4 > loaded) { fail("Truncated file."); return 1; }
		dpos += 4 + be32(buf + (u16)dpos);
	}
	if (dpos >= loaded) { fail("Truncated file."); return 1; }
	p = (u16)dpos;
	puts_("Title : "); putstr_file(buf + p); while (buf[p++] && p < loaded) ; crlf();
	puts_("Author: "); putstr_file(buf + p); while (buf[p++] && p < loaded) ; crlf();
	while (buf[p++] && p < loaded) ;   /* comentario: nao mostrado */
	if (p >= loaded) { fail("Truncated file."); return 1; }
	data = buf + p;

	if ((u32)p + 14UL * nf > loaded) {
		if (loaded >= BUFSZ) {
			puts_("Song too long for V1 memory (max ~");
			putu((BUFSZ - p) / 14UL); puts_(" frames, song has ");
			putu(nf); puts_(")."); crlf();
		} else fail("Truncated file.");
		return 1;
	}
	nframes16 = (u16)nf; nf16 = nframes16;
	loopf = (loopf32 < nf) ? (u16)loopf32 : 0;

	vdp = (RG9SAV & 2) ? 50 : 60;
	if (force) vdp = force;
	puts_("Frames: "); putu(nf); puts_("  rate: "); putu(rate);
	puts_(" Hz  clock: "); putu(clock); puts_(" Hz  length: ");
	putu(nf / rate); puts_(" s"); crlf();
	puts_("Video : "); putu(vdp); puts_(force ? " Hz (forced)" : " Hz (from VDP R9)"); crlf();
	puts_("Press any key to stop."); crlf();

	ratio_init(clock);
	f = 0; adv = 0;
	play_frame(0);
	last = jif();
	for (;;) {
		now = jif();
		if (now == last) continue;
		adv += (u16)(now - last) * rate;
		last = now;
		if (adv >= vdp) {
			f += adv / vdp; adv %= vdp;
			while (f >= nframes16) f = f - nframes16 + loopf;
			play_frame(f);
			if (bdos(0x0B, 0) != 0) { bdos(0x08, 0); break; }
		}
	}
	silence();
	return 0;
}
