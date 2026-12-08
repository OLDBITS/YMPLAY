/* pcmy.c - overlay do YMT1/YMT2 (YM-Tracker) pelo OPL4 (Y246; antes dentro de ymsxtari.c, Y242; prototipo EXP11): 3 vozes de amostras sem registradores do AY; so com /O.
   Ligado em C000h (a janela C000h..D007h fica livre durante a reproducao de PCM: medido, 0 acessos em 20 s). Variaveis proprias em CE00h (so zeradas aqui, nada inicializado).
   amostras na SRAM em 220000h (XOR 80h), 2 cabecalhos por amostra (slot 32+2d sem laco = cauda silenciosa; 32+2d+1 com laco = ultimos repLen bytes); a cada quadro cada voz le
   noteOn/volume|laco/freq (planos de-intercalados lidos direto da mapper, 1 byte por vez); canais 0..2; altura por multiplicacao; volume = TL pela tabela + 16. */
#include "eng.h"

static u8 ymt_nv, ymt_shift, ymt_il;
static u8 ymt_ok[8];                      /* bit d: a amostra d existe */
static u16 ymt_vf[3];
static u8 ymt_vv[3], ymt_run[3], ymt_fb[3][4];
#define YMT_SLOT    32
#define YMT_BASE_TL 16
static const u8 ymt_tl[64] = { 127, 96, 80, 71, 64, 59, 54, 51, 48, 45, 43, 40, 38, 37, 35, 33, 32, 30, 29, 28, 27, 25, 24, 23, 22, 21, 20, 20, 19, 18, 17, 16, 16, 15, 14, 14, 13, 12, 12, 11, 11, 10, 9, 9, 8, 8, 7, 7, 6, 6, 5, 5, 4, 4, 4, 3, 3, 2, 2, 2, 1, 1, 0, 0 };

static u8 getb1(u32 pos)                 /* 1 byte direto da mapper: os quadros leem planos distantes, o cache de 256 B do getb nao serve */
{
	mp_seg = segtab[(u16)(pos >> 14)]; mp_off = (u16)pos & 0x3FFF; mp_n = 1;
	mp_rd(); cblk = 0xFFFF;
	return mp_buf[0];
}
static u32 ymt_load(u32 p, u16 nd, u8 t2)       /* p = inicio da tabela de amostras; devolve o inicio dos dados da trilha */
{
	u16 d, sz, rl, k;
	u32 a = 0x220000UL;
	for (k = 0; k < 8; k++) ymt_ok[k] = 0;
	o_wr(2, 1);
	for (d = 0; d < nd; d++) {
		sz = rd16(p); p += 2; rl = sz;
		if (t2) { rl = rd16(p); p += 4; }
		if (rl > sz) rl = sz;
		if (d < 48 && sz && sz < 65500U) {
			opl_addr(a);
			for (k = 0; k < sz; k++) o_wr(6, (u8)(getb(p + k) ^ 0x80));
			for (k = 0; k < 16; k++) o_wr(6, 0);
			pcm_hdr((u8)(YMT_SLOT + 2 * d), a, sz, (u16)(0 - (u16)(sz + 16)));
			pcm_hdr((u8)(YMT_SLOT + 2 * d + 1), a, (u16)(sz - rl), (u16)(0 - sz));
			ymt_ok[d >> 3] |= (u8)(1 << (d & 7));
			a += (u32)sz + 16;
		}
		p += sz;
	}
	o_wr(2, 0x10);
	return p;
}
static void ymt_tlw(u8 ch, u8 vol)
{
	u8 tl = ymt_tl[vol];
	if (vol) { tl += YMT_BASE_TL; if (tl > 126) tl = 126; }
	o_wr(0x50 + ch, (u8)((tl << 1) | 1));
}
void pcmy_reset(void) { u8 v; for (v = 0; v < 3; v++) { ymt_run[v] = 0; ymt_vf[v] = 0; ymt_vv[v] = 0; } }
void pcmy_frame(u16 f)
{
	u8 v, k, w, kon = 0;
	u16 f16;
	volatile u8 dly;
	for (v = 0; v < ymt_nv; v++) {                    /* passo 1: le os 4 bytes de cada voz e faz o KEY-OFF das que tocam nota nova */
		for (k = 0; k < 4; k++) ymt_fb[v][k] = getb1(plane_off[v * 4 + k] + f);
		f16 = ((u16)ymt_fb[v][2] << 8) | ymt_fb[v][3];
		w = ymt_fb[v][0];
		if (f16 && w != 0xFF && w < 48 && (ymt_ok[w >> 3] & (1 << (w & 7)))) { o_wr(0x68 + v, 0); kon |= (u8)(1 << v); }
	}
	if (kon) for (dly = 0; dly < 40; dly++) ;          /* o key-off precisa durar mais que uma amostra do OPL4 (~23 us) */
	for (v = 0; v < ymt_nv; v++) {                    /* passo 2: onda, altura, volume e key-on */
		f16 = ((u16)ymt_fb[v][2] << 8) | ymt_fb[v][3];
		w = ymt_fb[v][1];
		if (!f16) { if (ymt_run[v]) { o_wr(0x68 + v, 0); ymt_run[v] = 0; } ymt_vf[v] = 0; continue; }
		if (kon & (1 << v)) {
			o_wr(0x08 + v, (u8)(0x80 + YMT_SLOT + 2 * ymt_fb[v][0] + ((w & 0x40) ? 1 : 0)));
			pcm_pitch(v, f16, ymt_shift); ymt_tlw(v, (u8)(w & 63));
			o_wr(0x68 + v, 0x80);
			ymt_vf[v] = f16; ymt_vv[v] = (u8)(w & 63); ymt_run[v] = 1;
		} else if (ymt_run[v]) {
			if (f16 != ymt_vf[v]) { pcm_pitch(v, f16, ymt_shift); ymt_vf[v] = f16; }
			if ((u8)(w & 63) != ymt_vv[v]) { ymt_tlw(v, (u8)(w & 63)); ymt_vv[v] = (u8)(w & 63); }
		}
	}
	for (v = 0; v < ymt_nv; v++) pcm_vu(v, ymt_run[v] ? (u8)(ymt_vv[v] >> 2) : 0, ymt_vf[v]);
}
const char *pcmy_open(u32 fsize)          /* cabecalho, textos e amostras do YMT; 0 = ok */
{
	static const char tl8[] = "LeOnArD!";
	u8 i;
	u32 p, attr, nf;
	u16 nd;
	if (!opl_ok) opl_ok = opl_detect();
	if (!opl_ok) return "No OPL4 found.";
	for (i = 0; i < 8; i++) if (getb(4 + i) != (u8)tl8[i]) return "Bad YMT header.";
	ymt_ver = (u8)getb(3); ymt_nv = (u8)rd16(12); song_rate = rd16(14); nf = rd32(16); nd = rd16(24); attr = rd32(26);
	ymt_shift = 0; if (ymt_ver == '2') ymt_shift = (u8)((attr >> 28) & 15);
	ymt_il = (u8)(attr & 1);
	if (!ymt_il) return "Non-interleaved YMT not supported.";
	if (ymt_nv < 1 || ymt_nv > 3 || song_rate == 0 || nf == 0) return "Unsupported YMT.";
	p = skipcp(30UL, fsize, ttl); p = skipcp(p, fsize, aut); p = skipcp(p, fsize, cmt);
	scr_text(22, 0, "Loading samples ...", 32, 1);
	p = ymt_load(p, nd, (u8)(ymt_ver == '2'));
	if (p + 4UL * ymt_nv * nf > fsize) return "Truncated file.";
	data_off = p; nframes = nf; song_clock = 2000000UL; fmt_ch = 'T'; np = (u8)(4 * ymt_nv); fm_np = np; fxfmt = 2; ymt_on = 1;
	return 0;
}