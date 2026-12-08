/* pcmm.c - overlay do MIX1 (Digi-Mix) pelo OPL4 (Y246; desenho do Y244, so com /O): uma fila de blocos de PCM; cada peca = um bloco (blocos > 65535 amostras divididos em pecas de 60000),
   tocada no canal 0 ou 1 alternados, com 2 cabecalhos (slots 120/121). PCM na SRAM em 230000h. A troca e feita no instante certo DENTRO de um quadro: pcmm_frame (chamado no inicio de cada
   quadro) arma o timer 1 do OPL4 para o tempo que falta (<= 20 ms), espera o flag com DI (o_wait) e faz key-off/key-on; a peca seguinte ja fica preparada no outro canal.
   Medido nos 7 arquivos reais: blocos de 0,109 s a 25 s (o calculo da peca seguinte, ~15 ms, cabe). Variaveis proprias em CE00h. */
#include "eng.h"

#define MIX_BASE 0x230000UL
#define MIX_SLOT 120
static u16 mix_nb, mix_bi, mix_k;
static u32 mix_tab, mix_boff, mix_due, mx_a, mx_d, mix_d0;
static u16 mx_l, mx_f, mix_cf, mix_cl, mix_spf;
static u32 mix_pcm0, mix_cs, mix_pos;
static u8 mix_xr, mix_clp;
static u8 mx_lp, mix_done, mix_has, mix_ch, mix_go;
static u32 mix_dur(u32 n, u16 f)         /* duracao em 1/256 de quadro: n * (song_rate * 256) / f, sem estourar 32 bits */
{
	u32 K = (u32)song_rate << 8, q = n / f, r;
	if (q > 270000UL) return 0xFFFFFFFFUL;
	r = n - q * f;
	return q * K + (r * K) / f;
}
static u8 mix_next(void)                  /* prepara em mx_* a proxima peca; 0 = acabaram os blocos */
{
	u32 e, st, len, n;
	u16 rep, f;
	for (;;) {
		if (mix_bi >= mix_nb) return 0;
		e = mix_tab + 12UL * mix_bi;
		st = rd32(e); len = rd32(e + 4); rep = rd16(e + 8); f = rd16(e + 10);
		if (!len || !rep || !f || (len > 65535UL && rep > 1)) { mix_bi++; mix_boff = 0; continue; }     /* bloco longo com repeticao nao e suportado */
		mx_f = f; mx_a = MIX_BASE + st + mix_boff;
		if (len <= 65535UL) { mx_l = (u16)len; mx_lp = (u8)(rep > 1); n = len * rep; mix_bi++; }
		else { n = len - mix_boff; if (n > 60000UL) n = 60000UL; mx_l = (u16)n; mx_lp = 0; mix_boff += n; if (mix_boff >= len) { mix_bi++; mix_boff = 0; } }
		mx_d = mix_dur(n, f);
		return 1;
	}
}
static void mix_cur(void)                 /* a peca que acaba de entrar: taxa, posicao no PCM, tamanho, laco; a posicao de reproducao volta a 0 */
{
	mix_cf = mx_f; mix_cs = mx_a - MIX_BASE; mix_cl = mx_l; mix_clp = mx_lp; mix_pos = 0; mix_spf = mx_f / song_rate;
}
static u8 mix_level(void)                 /* Y250: pico (0..15) de 8 amostras REAIS do quadro, lidas do arquivo na mapper */
{
	u8 k, a, m = 0;
	u32 p;
	signed char t;
	for (k = 0; k < 8; k++) {
		p = mix_pos + (u32)k * (mix_spf >> 3);
		if (mix_clp) { while (p >= mix_cl) p -= mix_cl; } else if (p >= mix_cl) p = (u32)mix_cl - 1;
		p += mix_pcm0 + mix_cs;
		mp_seg = segtab[(u16)(p >> 14)]; mp_off = (u16)p & 0x3FFF; mp_n = 1; mp_rd(); cblk = 0xFFFF;
		t = (signed char)(mp_buf[0] ^ mix_xr); a = (u8)(t < 0 ? -t : t);
		if (a > m) m = a;
	}
	m >>= 3; return m > 15 ? 15 : m;
}
static void mix_prep(u8 c)                /* grava cabecalho, altura e volume da peca mx_* no canal c (em key-off) */
{
	o_wr(2, 1);
	pcm_hdr((u8)(MIX_SLOT + c), mx_a, mx_lp ? 0 : (u16)(mx_l - 1), (u16)(0 - mx_l));        /* sem repeticao: laco de 1 amostra no fim (segura o ultimo valor em vez de repetir o inicio) */
	o_wr(2, 0x10);
	o_wr(0x68 + c, 0);
	o_wr(0x08 + c, (u8)(0x80 + MIX_SLOT + c));
	pcm_pitch(c, mx_f, 0);
	o_wr(0x50 + c, 1);                                  /* TL 0 */
}
void pcmm_begin(u32 f)                    /* inicio da musica (ou do laco) no quadro f */
{
	mix_k = (u16)((12392UL << 8) / song_rate);   /* c = r * mix_k >> 16 contagens do timer 1 */
	mix_bi = 0; mix_boff = 0; mix_ch = 0; mix_done = 0;
	if (!mix_next()) { mix_done = 1; return; }
	mix_prep(0); mix_d0 = mx_d; mix_go = 1; mix_cur();        /* key-on na primeira borda de quadro (pcmm_frame) */
	mix_has = mix_next();
	if (mix_has) mix_prep(1);
}
void pcmm_resume(u32 f)                   /* depois da pausa: a peca em curso foi calada; a proxima entra no quadro seguinte */
{
	mix_due = (f << 8) + 256;
}
static void mix_step(u16 f)
{
	u32 t = (u32)f << 8, r;
	u16 c;
	if (mix_done) return;
	if (mix_go) { mix_go = 0; o_wr(0x68, 0x80); mix_due = t + mix_d0; return; }
	if (mix_due >= t + 256) return;
	r = (mix_due > t) ? mix_due - t : 0;
	if (r > 3) { c = (u16)((r * mix_k) >> 16); c = (c > 56) ? (u16)(c - 56) : 0;   /* ~4,5 ms: atraso medido entre a borda do quadro e a chegada aqui */
		if (c) o_wait((u8)(c > 250 ? 250 : c)); }
	o_wr(0x68 + mix_ch, 0);
	if (!mix_has) { mix_done = 1; return; }
	mix_ch ^= 1;
	o_wr(0x68 + mix_ch, 0x80);
	mix_due += mx_d; mix_cur();
	mix_has = mix_next();
	if (mix_has) mix_prep((u8)(mix_ch ^ 1));
}
void pcmm_frame(u16 f)
{
	mix_step(f);
	if (mix_done) pcm_vu(0, 0, mix_cf);
	else { pcm_vu(0, mix_level(), mix_cf); mix_pos += mix_spf; if (mix_clp) while (mix_pos >= mix_cl) mix_pos -= mix_cl; }       /* Y250: MONO = so a voz A, com o nivel real do PCM */
}
static void mix_load(u32 pos, u32 rem, u8 xr)       /* PCM do arquivo (mapper) -> SRAM, 256 B por vez */
{
	u16 n;
	o_wr(2, 1);
	opl_addr(MIX_BASE);
	while (rem) {
		n = (u16)(0x4000 - ((u16)pos & 0x3FFF)); if (n > 256) n = 256; if ((u32)n > rem) n = (u16)rem;
		mp_seg = segtab[(u16)(pos >> 14)]; mp_off = (u16)pos & 0x3FFF; mp_n = n; mp_rd();
		o_n = n; o_x = xr; o_put6();
		pos += n; rem -= n;
	}
	cblk = 0xFFFF;
	o_wr(2, 0x10);
}
const char *pcmm_open(u32 fsize)          /* cabecalho, textos, PCM na SRAM e duracao total; 0 = ok */
{
	static const char tm[] = "LeOnArD!";
	u8 i;
	u32 p, attr, psz, nf;
	if (!opl_ok) opl_ok = opl_detect();
	if (!opl_ok) return "No OPL4 found.";
	for (i = 0; i < 8; i++) if (getb(4 + i) != (u8)tm[i]) return "Bad MIX1 header.";
	attr = rd32(12); psz = rd32(16); p = rd32(20);
	if (p > 400UL || p == 0 || psz > 0xD0000UL) return "MIX1 too big.";
	mix_nb = (u16)p; mix_tab = 24; p = 24UL + 12UL * mix_nb;
	p = skipcp(p, fsize, ttl); p = skipcp(p, fsize, aut); p = skipcp(p, fsize, cmt);
	if (p + psz > fsize) return "Truncated file.";
	scr_text(22, 0, "Loading samples ...", 32, 1);
	mix_pcm0 = p; mix_xr = (u8)((attr & 1) ? 0 : 0x80);
	mix_load(p, psz, mix_xr);
	mix_f0 = rd16(34);
	song_rate = (RG9SAV & 2) ? 50 : 60; song_clock = 2000000UL; fmt_ch = 'M';
	mix_bi = 0; mix_boff = 0; nf = 0;
	while (mix_next()) { nf += mx_d; if (nf > 0xF0000000UL) break; }
	nf >>= 8; if (nf > 65535UL) nf = 65535UL; if (!nf) nf = 1;
	data_off = 0; nframes = nf; np = 0; fm_np = 0; fxfmt = 2; mix_on = 1;
	return 0;
}