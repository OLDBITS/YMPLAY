/* YMPLAY2 - V2.4: YM3/YM3b/YM5/YM6, sem compactacao ou em LHA lh5, guardado na MAPPER do MSX-DOS 2 (sem o limite de 40 KB da V1).
   Mesmo som da V1; a diferenca e o acesso aos dados: 14 cursores de 64 B, um por registrador (formato intercalado).
   /T = modo de teste: percorre os quadros pelos cursores e imprime hashes (conferidos no PC por check_v21.py).
   Mensagens em ingles. Decisoes: AJUSTES.TXT (Y09..Y11), docs\PLANO_V2.TXT. */

#include "dosio.h"
#include "lh5.h"

extern u8 mp_init(void);
extern u8 mp_alloc(void);
extern void mp_free(u8 seg);
extern void mp_rd(void);
extern void mp_rdd(void);
extern void mp_wr(void);
extern void mp_wrs(void);
extern volatile u16 mp_src;
extern const u16 mp_imgend;      /* fim da imagem do programa (s__HEAP) */
extern volatile u16 fm_in, fm_rf, fm_out, fm_f;   /* fastmath.s: reescala e leitura rapidas */
extern volatile u8 fm_n, fm_rq;
extern u8 *fm_bp[16];
extern u8 fm_rv[16];
extern u8 fm_o[14];
extern volatile u8 fm_idx;
extern u16 fm_mi[6];
extern u16 fm_mo[6];
extern u8 fm_tab[256];
extern void fm_write(void);
extern void fm_scale(void);
extern void fm_read16(void);
extern void fm_burst(void);
extern void fm_pollinit(void);           /* modo de varredura (musicas com digidrum): DI, R#15 = 0 */
extern void fm_pollend(void);
extern u8 fm_vpoll(void);                /* 1 = flag de quadro do VDP ligado (limpa, conta o JIFFY) */
extern u8 fm_keys(void);                 /* 1 = alguma tecla pressionada (matriz do teclado) */
extern volatile u8 mp_noei;              /* a mapper nao reativa as interrupcoes */              /* toca amostras de digidrum ate acabarem ou o JIFFY mudar */
extern volatile u16 fm_dptr, fm_drem;
extern volatile u8 fm_dn, fm_dreg, fm_dlast;
extern u8 lh5_dtext[8192];               /* janela do lh5: depois de descompactar vira buffer das amostras */
extern volatile u8 fm_np;              /* planos lidos por fm_read16: 14, ou 16 quando o arquivo tem r14/r15 (efeitos) */
extern volatile u8 mp_tot, mp_free_n, mp_err, mp_seg;
extern volatile u16 mp_off, mp_n, mp_dst;
extern u8 mp_buf[256];

__sfr __at (0xA0) PSG_A;
__sfr __at (0xA1) PSG_D;
volatile __at (0xFC9E) u16 JIFFY;
volatile __at (0xFFE8) u8 RG9SAV;   /* espelho do R9 do VDP: bit 1 = 50 Hz */
__at (0x005C) u8 fcb[36];

static u8 segtab[255];
static u8 nsegs;

/* ---------- acesso byte a byte ao arquivo na mapper (so o cabecalho) ---------- */
static u16 cblk = 0xFFFF;
static u8 getb(u32 pos)
{
	u16 blk = (u16)(pos >> 8);
	if (blk != cblk) {
		mp_seg = segtab[blk >> 6]; mp_off = (u16)(blk & 63) << 8; mp_n = 256;
		mp_rd();
		cblk = blk;
	}
	return mp_buf[(u8)pos];
}
static u16 rd16(u32 p) { return ((u16)getb(p) << 8) | getb(p + 1); }
static u32 rd32(u32 p)
{
	return ((u32)getb(p) << 24) | ((u32)getb(p + 1) << 16) | ((u32)getb(p + 2) << 8) | getb(p + 3);
}
static u32 skipstr(u32 p, u32 lim, u8 show)
{
	u8 c;
	while (p < lim && (c = getb(p++)) != 0)
		if (show) putch((c >= 32 && c < 127) ? c : '?');
	return p;
}

/* ---------- 14 cursores: pb[k] guarda 64 quadros do registrador k, a partir do quadro cur_s[k] ---------- */
extern u16 lh5_left[];                              /* 2038 B do lh5, livres depois de descompactar: servem de buffers dos cursores (1024 B) */
#define pb ((u8 (*)[64])lh5_left)                    /* pb[k][i]: 16 cursores de 64 B */
static long cur_s[16];
static u8 cs8[16];            /* byte baixo de cur_s: indice = (u8)f - cs8[k] */
static long next_refill;
static u16 next16;               /* next_refill limitado a 16 bits (nframes <= 65535): teste rapido por quadro */
static u32 nframes, data_off;
static u8 xmode;                /* /X: perfil e teste exaustivo da reescala (so no build de verificacao) */
static u8 np = 14;                 /* planos com cursor: 14, ou 16 se o arquivo tem r14/r15 */
static u32 plane_off[16];
static u8 fxfmt = 2;               /* codificacao dos efeitos: 0 = YM5 (layout do YM4), 1 = YM6, 2 = sem efeitos (YM3, ou arquivo sem r14/r15) */
static u16 ndrums;                /* amostras de digidrum do arquivo */       /* data_off + k * nframes: posicao do plano k no arquivo (calculado uma vez) */

static void fill(u8 k, long s)
{
	long start = (s < 0) ? 0 : s;
	long end = s + 64;
	u8 *dest;
	u32 pos;
	u16 cnt;
	if (end > (long)nframes) end = nframes;
	cur_s[k] = s; cs8[k] = (u8)s; fm_bp[k] = (u8 *)((u16)pb[k] - (u16)s);   /* fm_bp[k] + f == &pb[k][f - s] */
	if (end <= start) return;
	cnt = (u16)(end - start);
	dest = pb[k] + (u16)(start - s);
	pos = plane_off[k] + (u32)start;
	while (cnt) {
		u16 off = (u16)pos & 0x3FFF;
		u16 ch = 0x4000 - off;
		if (ch > cnt) ch = cnt;
		mp_seg = segtab[(u16)(pos >> 14)]; mp_off = off; mp_n = ch; mp_dst = (u16)dest;
		mp_rdd();
		pos += ch; dest += ch; cnt -= ch;
	}
}

static void recalc(void)
{
	u8 k; long m = cur_s[0] + 64;
	for (k = 1; k < np; k++) if (cur_s[k] + 64 < m) m = cur_s[k] + 64;
	next_refill = m; next16 = (m > 65535L) ? 65535 : (u16)m;
}

/* bloco do cursor k comeca em quadros = 4k (mod 64): no maximo uma recarga a cada 4 quadros */
static u16 lastf = 0xFFFF;     /* ultimo quadro processado por ensure16; quadros consecutivos usam o caminho rapido */
static void seek(long f)
{
	u8 k;
	lastf = (u16)f - 1;
	for (k = 0; k < np; k++) fill(k, f - (long)((f + 64 - 4 * k) & 63));
	recalc();
}

static void ensure(long f)
{
	u8 k;
	if (f < next_refill) return;
	for (k = 0; k < np; k++)
		if (f >= cur_s[k] + 64) fill(k, f - (long)((f + 64 - 4 * k) & 63));
	recalc();
}

/* recarga de um bloco inteiro do cursor k que comeca no quadro s (s < nframes): caminho rapido, sem aritmetica de 32 bits alem da posicao */
static void fill_at(u8 k, u16 s)
{
	u8 *dest = pb[k];
	u16 cnt = 64;
	u32 pos;
	if ((u32)s + 64 > nframes) cnt = (u16)(nframes - s);
	cur_s[k] = s; cs8[k] = (u8)s; fm_bp[k] = (u8 *)((u16)pb[k] - s);
	pos = plane_off[k] + s;
	while (cnt) {
		u16 off = (u16)pos & 0x3FFF;
		u16 ch = 0x4000 - off;
		if (ch > cnt) ch = cnt;
		mp_seg = segtab[(u16)(pos >> 14)]; mp_off = off; mp_n = ch; mp_dst = (u16)dest;
		mp_rdd();
		pos += ch; dest += ch; cnt -= ch;
	}
}

/* quadro consecutivo: so o cursor k = (f/4) mod 16 (se < np) comeca bloco novo, e so quando f e multiplo de 4.
   Qualquer salto de quadro cai no caminho geral ensure(). */
static void ensure16(u16 f)
{
	u8 k;
	if (f == (u16)(lastf + 1)) {
		lastf = f;
		if (f & 3) return;
		k = (u8)((f >> 2) & 15);
		if (k < np) fill_at(k, f);
		return;
	}
	lastf = f;
	ensure((long)f);
}
/* ---------- PSG (igual a V1) ---------- */
static void psg(u8 reg, u8 v) { PSG_A = reg; PSG_D = v; }

static void memo_reset(void) { u8 i; for (i = 0; i < 6; i++) { fm_mi[i] = 0; fm_mo[i] = 0; } }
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
	fm_rf = ratio_f; fm_rq = ratio_q;
	memo_reset();
	{   /* fm_tab[t][n] = (n * ratio_f) << (4 * t), 32 bits little endian: a reescala vira 2 a 4 consultas somadas */
		u8 t, n, *d = fm_tab;
		u32 v;
		for (t = 0; t < 4; t++)
			for (n = 0; n < 16; n++) {
				v = ((u32)n * ratio_f) << (4 * t);
				*d++ = (u8)v; *d++ = (u8)(v >> 8); *d++ = (u8)(v >> 16); *d++ = (u8)(v >> 24);
			}
	}
}
#ifndef YM_NOTEST
static u16 scale(u16 p)
{
	u32 t = (u32)p * ratio_f + 0x8000UL;
	u32 r = t >> 16;
	if (ratio_q) r += (u32)p * ratio_q;
	return (r > 0xFFFFUL) ? 0xFFFF : (u16)r;
}
#endif
#ifndef YM_NOTEST
/* ---------- calculo dos registradores do PSG de um quadro ----------
   o[0..12] = r0..r12 a gravar; o[13] = valor de r13, ou 0xFF = nao grava.
   calc_c = REFERENCIA (a conta original, lenta, em C); calc_fast = a usada ao tocar (assembly).
   O modo /T confere uma contra a outra em todos os quadros. */
static void calc_c(u16 f, u8 *o)
{
	u8 r[14]; u8 i; u16 n, p;
	for (i = 0; i < 14; i++) r[i] = pb[i][(u8)((u8)f - cs8[i])];
	for (i = 0; i < 3; i++) {
		p = scale(((u16)(r[2 * i + 1] & 15) << 8) | r[2 * i]);
		if (p > 4095) p = 4095;
		o[2 * i] = (u8)p; o[2 * i + 1] = (u8)(p >> 8);
	}
	n = scale(r[6] & 31); if (n > 31) n = 31;
	o[6] = (u8)n;
	o[7] = (r[7] & 0x3F) | 0x80;    /* bit 7 = 1, bit 6 = 0: portas do MSX */
	o[8] = r[8] & 0x1F; o[9] = r[9] & 0x1F; o[10] = r[10] & 0x1F;
	n = scale(((u16)r[12] << 8) | r[11]);   /* ordem do hardware: r11 fino, r12 grosso */
	o[11] = (u8)n; o[12] = (u8)(n >> 8);
	o[13] = (r[13] != 0xFF) ? (r[13] & 0x0F) : 0xFF;
}
#endif

/* ---------- decodificacao dos efeitos de um quadro (V3.1) a partir de fm_rv[0..15] ----------
   por slot (0 = efeito 1, 1 = efeito 2): type 0 nenhum, 1 SID, 2 digidrum, 3 Sinus-SID, 4 Sync-Buzzer; so conta se VALIDO:
   voz ativa, prediv e contagem do timer nao nulos e, no digidrum, numero de amostra existente. Codificacao: docs\PLANO_V3.TXT secao 1. */
typedef struct { u8 type, voice, prm, pd, cnt; } fxev;
static fxev fxe[2];

static void fx_decode(void)
{
	u8 e, sel, voice, pd, cnt, type, prm, vol;
	for (e = 0; e < 2; e++) {
		fxe[e].type = 0; fxe[e].voice = 0; fxe[e].prm = 0; fxe[e].pd = 0; fxe[e].cnt = 0;
		if (fxfmt > 1) continue;
		sel = fm_rv[e ? 3 : 1];
		voice = (sel >> 4) & 3;
		if (!voice) continue;
		pd = (e ? fm_rv[8] : fm_rv[6]) >> 5;
		cnt = fm_rv[e ? 15 : 14];
		if (!pd || !cnt) continue;
		vol = fm_rv[8 + voice - 1];
		if (fxfmt == 0) {                       /* YM5 (layout do YM4): efeito 1 = SID, efeito 2 = digidrum */
			if (e == 0) { type = 1; prm = fm_rv[5] >> 4; }
			else { type = 2; prm = vol & 31; if (prm >= ndrums) continue; }
		} else {                                /* YM6: tipo em R1/R3 bits 7-6 */
			switch ((sel >> 6) & 3) {
			case 0: type = 1; prm = vol & 15; break;
			case 1: type = 2; prm = vol & 31; if (prm >= ndrums) continue; break;
			case 2: type = 3; prm = vol & 15; break;
			default: type = 4; prm = vol & 15; break;
			}
		}
		fxe[e].type = type; fxe[e].voice = voice; fxe[e].prm = prm; fxe[e].pd = pd; fxe[e].cnt = cnt;
	}
}

/* ---------- aproximacao dos efeitos SID e Sinus-SID (V3.2): so a ALTURA, o timbre e simplificado ----------
   O SID real alterna o volume da voz entre 0 e VMAX a cada tick do timer (2457600 / (divisor * contagem) Hz) com o tom da voz rodando; o PSG
   do MSX nao tem esse timer. Aproximacao: o tom da voz passa a ser um tom na frequencia timer/2 (SID) ou timer/8 (Sinus-SID: 8 passos por ciclo),
   com volume VMAX e tom ligado no mixer. Periodo do PSG = 1789773 / (16 * f): P = divisor * contagem * K / 65536, com K = 5966 (SID) ou 23864 (Sinus).
   As alturas (timer/2, timer/8) sao SUPOSICOES por analogia: so o ouvido confirma. Digidrum e Sync-Buzzer ainda nao fazem nada. */
static const u8 divt[8] = {0, 4, 10, 16, 50, 64, 100, 200};
static u8 noeffect;               /* /N: desliga os efeitos (para comparar de ouvido) */

/* ---------- DIGIDRUM (V3.3) ----------
   As amostras do arquivo (<= 7940 B por arquivo no corpus) sao copiadas UMA VEZ para lh5_dtext ja convertidas para 4 bits (valor do registrador de volume
   do PSG, 0..15): 4 bits (atributo bit 2) direto; 8 bits: >> 4, somando 128 antes se com sinal (atributo bit 1) [conversao ASSUMIDA, nao esta na pagina lida].
   Ao disparar, a voz vira conversor D/A (tom e ruido desligados) e as amostras vao para o registrador de volume por um laco de assembly (fm_burst) nos
   intervalos entre os quadros: o trabalho do quadro roda primeiro, normalmente; o resto do tempo ate o proximo quadro do video e das amostras. Cada
   quadro deixa um buraco na amostra (trabalho do quadro + interrupcao do video). Taxa = 2457600 / (divisor * contagem) Hz. */
#define DD_K0   104      /* ciclos por amostra alem do DJNZ: laco de burst = 104 + 14 n no openMSX (13 + 1 espera de M1 por DJNZ); 106 no laco anterior, MEDIDO */
#define DD_STEP 14       /* ciclos por volta do DJNZ (13 + 1 espera de M1) */
static u16 dd_off[16], dd_len[16];   /* maximo de amostras num arquivo do corpus = 16 (medido) */
static u8 dd_active, dd_enable, dd_voice, dd_any, pollmode;

static void dd_preload(u32 p, u16 nd, u32 attr, u32 limit)
{
	u16 i, off = 0;
	u32 len, k;
	u8 b;
	for (i = 0; i < 16; i++) { dd_off[i] = 0; dd_len[i] = 0; }
	if (nd > 16) nd = 16;
	for (i = 0; i < nd; i++) {
		len = rd32(p); p += 4;
		if (len && p + len <= limit && off + len <= 8192UL) {
			dd_off[i] = off; dd_len[i] = (u16)len; dd_any = 1;
			for (k = 0; k < len; k++) {
				b = getb(p + k);
				if (attr & 4) b &= 15;
				else { if (attr & 2) b += 128; b >>= 4; }
				lh5_dtext[off + (u16)k] = b;
			}
			off += (u16)len;
		}
		p += len;
	}
}

static void dd_start(u8 num, u8 voice, u8 pd, u8 cnt)
{
	u32 per;
	u16 n;
	if (!dd_enable || num >= 16 || !dd_len[num]) return;
	per = (((u32)((u16)divt[pd] * cnt)) * 23864UL + 8192UL) >> 14;     /* ciclos de CPU por amostra = 3579545 / taxa */
	n = (per > DD_K0 + DD_STEP) ? (u16)((per - DD_K0 + DD_STEP / 2) / DD_STEP) : 1;
	if (n > 255) n = 255;
	fm_dptr = (u16)(lh5_dtext + dd_off[num]); fm_drem = dd_len[num];
	fm_dn = (u8)n; fm_dreg = 8 + voice - 1; fm_dlast = lh5_dtext[dd_off[num]];
	dd_voice = voice - 1; dd_active = 1;
}

static void drum_burst(void)
{
	fm_burst();
	if (!fm_drem) dd_active = 0;
}

static void fx_apply(u8 *o)
{
	u8 e, v;
	u32 x;
	if ((fm_rv[1] | fm_rv[3]) & 0x30) {                  /* ha voz de efeito neste quadro */
		fx_decode();
		for (e = 0; e < 2; e++) {
			if (fxe[e].type == 2) { dd_start(fxe[e].prm, fxe[e].voice, fxe[e].pd, fxe[e].cnt); continue; }
			if (fxe[e].type != 1 && fxe[e].type != 3) continue;
			x = ((u32)((u16)divt[fxe[e].pd] * fxe[e].cnt) * (fxe[e].type == 1 ? 5966UL : 23864UL) + 32768UL) >> 16;
			if (x < 1) x = 1;
			if (x > 4095) x = 4095;
			v = fxe[e].voice - 1;
			o[2 * v] = (u8)x; o[2 * v + 1] = (u8)(x >> 8);
			o[7] &= (u8)~(1 << v);                          /* tom ligado nessa voz */
			o[8 + v] = fxe[e].prm & 15;                     /* volume = VMAX, sem envelope */
		}
	}
	if (dd_active) {                                       /* digidrum tocando: a voz e o conversor D/A */
		v = dd_voice;
		o[7] |= (u8)((1 << v) | (8 << v));                  /* tom e ruido desligados nessa voz */
		o[8 + v] = fm_dlast;
	}
}
static void calc_fast(u16 f, u8 *o)
{
	u8 i; u16 n;
	fm_f = f; fm_read16();
	for (i = 0; i < 3; i++) {
		fm_idx = i; fm_in = ((u16)(fm_rv[2 * i + 1] & 15) << 8) | fm_rv[2 * i]; fm_n = 12; fm_scale();
		n = fm_out; if (n > 4095) n = 4095;
		o[2 * i] = (u8)n; o[2 * i + 1] = (u8)(n >> 8);
	}
	fm_idx = 3; fm_in = fm_rv[6] & 31; fm_n = 5; fm_scale();
	n = fm_out; if (n > 31) n = 31;
	o[6] = (u8)n;
	o[7] = (fm_rv[7] & 0x3F) | 0x80;
	o[8] = fm_rv[8] & 0x1F; o[9] = fm_rv[9] & 0x1F; o[10] = fm_rv[10] & 0x1F;
	fm_idx = 4; fm_in = ((u16)fm_rv[12] << 8) | fm_rv[11]; fm_n = 16; fm_scale();
	o[11] = (u8)fm_out; o[12] = (u8)(fm_out >> 8);
	o[13] = (fm_rv[13] != 0xFF) ? (fm_rv[13] & 0x0F) : 0xFF;
}
#ifndef YM_NOTEST
static void write_regs(const u8 *o)
{
	u8 i;
	for (i = 0; i < 13; i++) psg(i, o[i]);
	if (o[13] != 0xFF) psg(13, o[13]);
}
#endif

static void play_frame(u16 f)
{
	ensure16(f);
	calc_fast(f, fm_o);
	if (fxfmt < 2) fx_apply(fm_o);
	fm_write();
}
static void silence(void) { psg(8, 0); psg(9, 0); psg(10, 0); psg(7, 0xB8); }

static u16 jif(void)
{
	u16 a = JIFFY, b;
	while ((b = JIFFY) != a) a = b;
	return a;
}

#ifndef YM_NOTEST
/* ---------- modo de teste /T ---------- */
static void putx32(u32 v)
{
	u8 i, d;
	for (i = 0; i < 8; i++) { d = (u8)(v >> 28); putch(d < 10 ? '0' + d : 'A' + d - 10); v <<= 4; }
}

/* hash: h = rotl1(h) ^ byte, sobre os 14 bytes de cada quadro visitado (stride quadros, a partir de start) */
static void pass(const char *name, long start, u16 stride)
{
	u32 h = 0, n = 0;
	long f;
	u8 k;
	seek(start);
	for (f = start; f < (long)nframes; f += stride) {
		ensure(f);
		for (k = 0; k < 14; k++) {
			h = (h << 1) | (h >> 31);
			h ^= pb[k][(u8)((u8)f - cs8[k])];
		}
		n++;
	}
	puts_(name); putch(' '); putx32(h); puts_(" n="); putu(n); crlf();
}

static void prof_one(u8 mode, u8 hz)
{
	u16 tp0, tp1, cf = (nframes > 1000UL) ? 1000 : (u16)nframes, ff;
	u8 ob[14];
	u32 c100;
	seek(0);
	tp0 = jif();
	for (ff = 0; ff < cf; ff++) {
		switch (mode) {
		case 1: ensure16(ff); break;
		case 2: ensure16(ff); fm_f = ff; fm_read16(); break;
		case 3: ensure16(ff); calc_fast(ff, ob); break;
		case 4: fm_write(); break;
		case 5: fm_idx = 5; fm_in = ff * 5u + 1; fm_n = 12; fm_mi[5] = ~fm_in; fm_scale(); fm_mi[5] = ~fm_in; fm_scale(); fm_mi[5] = ~fm_in; fm_scale(); fm_in &= 31; fm_n = 5; fm_mi[5] = ~fm_in; fm_scale(); fm_in = ff * 31u; fm_n = 16; fm_mi[5] = ~fm_in; fm_scale(); break;
		default: break;
		}
	}
	tp1 = jif();
	c100 = (u32)(u16)(tp1 - tp0) * (100000UL / hz) / cf;
	putu(c100 / 100); putch('.'); if (c100 % 100 < 10) putch('0'); putu(c100 % 100); puts_(" ms"); crlf();
}

/* /X: todos os 65536 valores de entrada: fm_scale (n=16; n=12 para <4096; n=5 para <32) contra o scale() em C da razao do arquivo */
static void scale_selftest(void)
{
	u32 i, bad = 0;
	u16 want;
	for (i = 0; i < 65536UL; i++) {
		want = scale((u16)i);
		fm_idx = 5; fm_in = (u16)i; fm_mi[5] = ~fm_in; fm_n = 16; fm_scale(); if (fm_out != want) bad++;
		if (i < 4096) { fm_mi[5] = ~fm_in; fm_n = 12; fm_scale(); if (fm_out != want) bad++; }
		if (i < 32) { fm_mi[5] = ~fm_in; fm_n = 5; fm_scale(); if (fm_out != want) bad++; }
	}
	puts_("scale selftest: ratio q="); putu(ratio_q); puts_(" f="); putu(ratio_f); puts_(", 65536+4096+32 comparisons, mismatches="); putu(bad); crlf();
}

static void run_test(u8 hz)
{
	u16 t0, t1, sum = 0;
	long f;
	u8 k;
	u32 c100;
	pass("P1", 0, 1);
	pass("P2", 1, 3);
	pass("P3", 0, 100);
	seek(0);
	t0 = jif();
	for (f = 0; f < (long)nframes; f++) {
		ensure(f);
		for (k = 0; k < 14; k++) sum += pb[k][(u8)((u8)f - cs8[k])];
	}
	t1 = jif();
	c100 = (u32)(u16)(t1 - t0) * (100000UL / hz) / nframes;
	puts_("Reader: "); putu(c100 / 100); putch('.'); if (c100 % 100 < 10) putch('0'); putu(c100 % 100);
	puts_(" ms/frame over "); putu(nframes); puts_(" frames ("); putu((u16)(t1 - t0)); puts_(" jiffies)"); crlf();
	{   /* P4: calc_fast x calc_c (referencia em C) em ate 6000 quadros: conta os quadros diferentes; hash da saida de calc_fast */
		u8 oa[14], ob[14], j;
		u32 h = 0, bad = 0;
		u16 n4 = (nframes > 6000UL) ? 6000 : (u16)nframes;
		seek(0);
		for (f = 0; f < (long)n4; f++) {
			ensure16((u16)f);
			calc_c((u16)f, oa);
			calc_fast((u16)f, ob);
			for (j = 0; j < 14; j++) if (oa[j] != ob[j]) { bad++; break; }
			for (j = 0; j < 14; j++) { h = (h << 1) | (h >> 31); h ^= ob[j]; }
		}
		puts_("P4 "); putx32(h); puts_(" n="); putu(n4); puts_(" frames differing fast/ref="); putu(bad); crlf();
	}
	{   /* P5: efeitos decodificados em ate 6000 quadros: hash dos 2 slots x 5 bytes por quadro e contagem de eventos por tipo */
		u32 h = 0, ct[5];
		u16 n5 = (nframes > 6000UL) ? 6000 : (u16)nframes;
		u8 e, j, b[5];
		for (j = 0; j < 5; j++) ct[j] = 0;
		seek(0);
		for (f = 0; f < (long)n5; f++) {
			ensure16((u16)f);
			fm_f = (u16)f; fm_read16();
			fx_decode();
			for (e = 0; e < 2; e++) {
				b[0] = fxe[e].type; b[1] = fxe[e].voice; b[2] = fxe[e].prm; b[3] = fxe[e].pd; b[4] = fxe[e].cnt;
				for (j = 0; j < 5; j++) { h = (h << 1) | (h >> 31); h ^= b[j]; }
				ct[b[0]]++;
			}
		}
		puts_("P5 "); putx32(h); puts_(" n="); putu(n5); puts_(" fmt="); putu(fxfmt); puts_(" planes="); putu(np);
		puts_(" T1="); putu(ct[1]); puts_(" T2="); putu(ct[2]); puts_(" T3="); putu(ct[3]); puts_(" T4="); putu(ct[4]); crlf();
	}
	{   /* P6: saida FINAL com efeitos aplicados (calc_fast + fx_apply): hash dos 14 bytes que vao ao PSG, ate 6000 quadros */
		u8 ob[14], j;
		u32 h = 0;
		u16 n6 = (nframes > 6000UL) ? 6000 : (u16)nframes;
		seek(0);
		for (f = 0; f < (long)n6; f++) {
			ensure16((u16)f);
			calc_fast((u16)f, ob);
			if (fxfmt < 2) fx_apply(ob);
			for (j = 0; j < 14; j++) { h = (h << 1) | (h >> 31); h ^= ob[j]; }
		}
		puts_("P6 "); putx32(h); puts_(" n="); putu(n6); crlf();
	}
	{   /* custo por quadro (leitura + calculo + escrita no PSG), ate 1000 quadros; faz barulho */
		u16 tp0, tp1, cf = (nframes > 1000UL) ? 1000 : (u16)nframes;
		u8 ow[14];
		seek(0);
		tp0 = jif();
		for (f = 0; f < (long)cf; f++) { ensure16((u16)f); calc_c((u16)f, ow); write_regs(ow); }
		tp1 = jif();
		c100 = (u32)(u16)(tp1 - tp0) * (100000UL / hz) / cf;
		puts_("play_frame reference (C): "); putu(c100 / 100); putch('.'); if (c100 % 100 < 10) putch('0'); putu(c100 % 100); puts_(" ms/frame"); crlf();
		seek(0);
		tp0 = jif();
		for (f = 0; f < (long)cf; f++) play_frame((u16)f);
		tp1 = jif();
		silence();
		c100 = (u32)(u16)(tp1 - tp0) * (100000UL / hz) / cf;
		puts_("play_frame fast: "); putu(c100 / 100); putch('.'); if (c100 % 100 < 10) putch('0'); putu(c100 % 100);
		puts_(" ms/frame over "); putu(cf); puts_(" frames"); crlf();
	}
	if (xmode) {
		/* perfil: custo por quadro de cada parte (ate 1000 quadros), descontando o laco vazio */
		static const char *const lab[6] = {"empty loop", "ensure16", "ensure16+read14", "ensure16+calc_fast", "fm_write (asm)", "5x fm_scale (sem memoria)"};
		u8 m;
		for (m = 0; m < 6; m++) { puts_("prof "); puts_(lab[m]); puts_(": "); prof_one(m, hz); }
		silence();
		scale_selftest();
	}
	puts_("TEST END"); crlf();
}

#endif

/* ---------- LHA: entrada pelo FCB, saida nos segmentos ---------- */
static u8 inbuf[128];
static u16 inpos;
static u32 inrem, outpos;
static u32 dc_next, dc_step;       /* Decrunching: limite (em bytes) do proximo percentual e passo (total / 100) */
static u8 dc_rem, dc_acc;           /* resto (total % 100) e acumulador: o limite avanca sem multiplicar nem dividir */
static u8 dc_pct;
static u8 showinfo;                /* /S: mostra as informacoes de cabecalho (Ajuste #2) */
static u8 play_up;                  /* 1 depois da primeira escrita: as atualizacoes de "Playing" sobem uma linha e voltam */
static char ob[40];                /* buffer de saida de uma linha: uma unica chamada BDOS 9 (a escrita caractere a caractere custava ~3 ms por caractere) */
static u8 ob_cp(const char *s)
{
	u8 i = 0;
	while (s[i]) { ob[i] = s[i]; i++; }
	return i;
}
static u8 ob_d2(u8 i, u8 v)         /* dois digitos de v (0..99), sem divisao */
{
	u8 t = '0';
	while (v >= 10) { v -= 10; t++; }
	ob[i++] = (char)t; ob[i++] = (char)('0' + v);
	return i;
}
static u16 dc_t;                    /* JIFFY da ultima atualizacao do percentual */
static void dc_show(u8 pct)         /* "Decrunching ... XX%" reescrito na mesma linha (CR), XX alinhado a direita em 3 colunas */
{
	u8 i = ob_cp("\rDecrunching ... ");
#ifdef YM_DCQUIET
	(void)pct; return;                /* so para MEDIR o custo da impressao */
#endif
	ob[i++] = (pct >= 100) ? '1' : ' ';
	if (pct >= 100) { ob[i++] = '0'; ob[i++] = '0'; }
	else if (pct >= 10) i = ob_d2(i, pct);
	else { ob[i++] = ' '; ob[i++] = (char)('0' + pct); }
	ob[i++] = '%'; ob[i] = '$';
	bdos(9, (u16)ob);
}
static u8 over;               /* bytes pedidos alem do fim do fluxo: validos ate 2, truncados muito mais (AJUSTES Y13) */

u8 lh5_in(void)
{
	if (inrem == 0) { if (over < 255) over++; return 0; }
	if (inpos == 128) { bdos(0x14, 0x5C); inpos = 0; }
	inrem--;
	return inbuf[inpos++];
}

/* grava a saida nos segmentos em pedacos que nao cruzam bloco de 256 B nem fronteira de segmento; mostra o percentual quando o inteiro muda */
void lh5_out(const u8 *p, u16 n)
{
	while (n) {
		u16 off = (u16)outpos & 0x3FFF;
		u16 ch = 256 - (off & 255);
		u16 sg = (u16)(outpos >> 14);
		if (ch > n) ch = n;
		mp_seg = segtab[sg]; mp_off = off; mp_n = ch; mp_src = (u16)p;
		mp_wrs();
		p += ch; n -= ch; outpos += ch;
#ifndef YM_NODC
		if (outpos >= dc_next) {
			while (outpos >= dc_next && dc_pct < 100) {    /* cruzou um ou mais percentuais (limite = k * total / 100, sem multiplicar) */
				dc_pct++;
				dc_next += dc_step; dc_acc += dc_rem;
				if (dc_acc >= 100) { dc_acc -= 100; dc_next++; }
			}
			if (dc_pct >= 100) dc_next = 0xFFFFFFFFUL;
			if (dc_pct >= 100 || (u16)(jif() - dc_t) >= 30) { dc_t = jif(); dc_show(dc_pct); }
		}
#endif
	}
}

#ifndef YM_NOCRC
static u16 crc_tab[16];      /* CRC16 (poli 0xA001, como o LHA) por nibble: 32 B em vez de 512 B de tabela de bytes */
static void crc_init(void)
{
	u16 n, c; u8 b;
	for (n = 0; n < 16; n++) {
		c = n;
		for (b = 0; b < 4; b++) c = (c & 1) ? (u16)((c >> 1) ^ 0xA001) : (u16)(c >> 1);
		crc_tab[n] = c;
	}
}static void puthex16(u16 v)
{
	u8 i, d;
	for (i = 0; i < 4; i++) { d = (u8)(v >> 12); putch(d < 10 ? '0' + d : 'A' + d - 10); v <<= 4; }
}
#endif
static void put_tenths(u32 t) { putu(t / 10); putch('.'); putu(t % 10); }
static u16 g_rate;                 /* taxa do arquivo, para a linha "Playing" */
static u8 tm, ts;                  /* duracao total (minutos, segundos) */
static void split_ms(u16 sec, u8 *m, u8 *s)   /* sec -> minutos e segundos por subtracao (sem divisao de 16 bits) */
{
	u8 mm = 0;
	while (sec >= 60) { sec -= 60; mm++; }
	*m = mm; *s = (u8)sec;
}
static void show_play(u16 sec)      /* "Playing MM:SS / MM:SS" reescrito na mesma linha (CR); uma chamada BDOS 9 */
{
	u8 m, s, i = ob_cp(play_up ? "\033A\033A\rPlaying " : "\rPlaying ");
	split_ms(sec, &m, &s);
	i = ob_d2(i, m); ob[i++] = ':'; i = ob_d2(i, s);
	ob[i++] = ' '; ob[i++] = '/'; ob[i++] = ' ';
	i = ob_d2(i, tm); ob[i++] = ':'; i = ob_d2(i, ts);
	if (play_up) { ob[i++] = '\033'; ob[i++] = 'B'; ob[i++] = '\033'; ob[i++] = 'B'; ob[i++] = '\r'; }
	ob[i] = '$';
	bdos(9, (u16)ob);
}
/* ---------- programa ---------- */
static void fail(const char *m) { puts_(m); crlf(); }

static u8 run(void)
{
	u8 *cl = (u8 *)0x81;
	u8 cln = *(u8 *)0x80;
	u8 i, vdp, force = 0, tmode = 0, cmode = 0, here, islha, lr;
	u32 fsize, p, attr, clock, loopf32, nf, total, orig = 0, packed = 0, hs = 0, nl = 0;
	u16 crc_h = 0, crc, blk, nblk, ta, tb;
	u16 rate, last, now, adv, nd, skip, chunks, c;
	long f, loopf, sec_next;
	u16 sec;

	for (i = 0; i + 1 < cln; i++)
		if (cl[i] == '/') {
			if ((cl[i + 1] | 0x20) == 't') tmode = 1;
			else if ((cl[i + 1] | 0x20) == 'c') cmode = 1;
			else if ((cl[i + 1] | 0x20) == 'x') xmode = 1;
			else if ((cl[i + 1] | 0x20) == 'n') noeffect = 1;
			else if ((cl[i + 1] | 0x20) == 's') showinfo = 1;
			else if (cl[i + 1] == '5' && cl[i + 2] == '0') force = 50;
			else if (cl[i + 1] == '6' && cl[i + 2] == '0') force = 60;
		}

#ifndef YM_NOTEST
	if (tmode) showinfo = 1;                 /* build de verificacao: /T mostra tudo (os testes leem esses textos) */
#endif
	puts_("YMPLAY2 V3.4 - YM3/YM5/YM6 player");
	if (showinfo) puts_(", LHA lh5 ok, data in mapper (internal PSG)");
	crlf();
	if (fcb[1] == ' ') { puts_("Usage: YMPLAY2 file.ym [/N] [/C] [/S] [/50|/60]"); crlf(); return 1; }
	if ((u16)&here < 0xC000 || mp_imgend >= 0x7F00) {
		fail("Memory layout unexpected (program must stay below 8000h)."); return 1;
	}
	if (!mp_init()) { fail("Needs MSX-DOS 2 with mapper."); return 1; }

	if (bdos(0x0F, 0x5C) != 0) { fail("Cannot open file."); return 1; }
	fsize = ((u32)fcb[19] << 24) | ((u32)fcb[18] << 16) | ((u32)fcb[17] << 8) | fcb[16];
	if (fsize < 40) { bdos(0x10, 0x5C); fail("File too short."); return 1; }
	fcb[0x20] = 0;
	bdos(0x1A, (u16)inbuf);
	if (bdos(0x14, 0x5C) != 0) { bdos(0x10, 0x5C); fail("Cannot read file."); return 1; }

	/* LHA lh5 (cabecalho nivel 0)? tamanho descompactado = orig; senao o arquivo e a propria musica */
	islha = (inbuf[2] == '-' && inbuf[3] == 'l' && inbuf[4] == 'h');
	total = fsize;
	if (islha) {
		nl = inbuf[21];
		if (inbuf[5] != '5' || inbuf[6] != '-' || inbuf[20] != 0 || 24 + nl > 120) {
			bdos(0x10, 0x5C); fail("Unsupported LHA archive (only lh5, header level 0)."); return 1;
		}
		packed = ((u32)inbuf[10] << 24) | ((u32)inbuf[9] << 16) | ((u32)inbuf[8] << 8) | inbuf[7];
		orig = ((u32)inbuf[14] << 24) | ((u32)inbuf[13] << 16) | ((u32)inbuf[12] << 8) | inbuf[11];
		crc_h = ((u16)inbuf[23 + nl] << 8) | inbuf[22 + nl];
		hs = inbuf[0] + 2UL;
		/* alguns arquivos tem tamanho do cabecalho/soma/tamanho compactado trocados por 'xx': ver AJUSTES Y12 */
		if (hs < 24 + nl || hs > 28 + nl) { hs = 24 + nl; packed = fsize - hs; }
		if (hs + packed > fsize) packed = fsize - hs;
		total = orig;
	}
	nsegs = (u8)((total + 16383UL) >> 14);
	if (total == 0 || total > 255UL * 16384UL || nsegs > mp_free_n) {
		bdos(0x10, 0x5C);
		puts_("Needs "); putu((total + 16383UL) >> 14); puts_(" segments, only "); putu(mp_free_n); puts_(" free."); crlf();
		return 1;
	}
	for (i = 0; i < nsegs; i++) {
		segtab[i] = mp_alloc();
		if (mp_err) { bdos(0x10, 0x5C); fail("Segment allocation failed."); nsegs = i; return 1; }
	}

	if (islha) {
		dc_step = orig / 100; dc_rem = (u8)(orig % 100); dc_acc = dc_rem; dc_next = dc_step; dc_pct = 0; dc_t = jif(); dc_show(0);
		inpos = (u16)hs; inrem = packed; outpos = 0; over = 0;
		ta = jif();
		lr = lh5_decode(orig);
		tb = jif();
		bdos(0x10, 0x5C);
		if (lr || outpos != orig) { crlf(); fail("Invalid compressed stream."); return 1; }
		if (over > 3) { crlf(); fail("Truncated archive (data ends before the stream does)."); return 1; }
		vdp = (RG9SAV & 2) ? 50 : 60;
		puts_(" - Unpacked in "); put_tenths((u32)(u16)(tb - ta) * 10UL / vdp); puts_(" s"); crlf();
		#ifndef YM_NOCRC
		if (cmode) {            /* /C: relê os segmentos e confere o CRC16 do cabecalho LHA (lento) */
			crc_init(); crc = 0;
			nblk = (u16)((orig + 255UL) >> 8);
			for (blk = 0; blk < nblk; blk++) {
				u16 n = 256, k;
				if (blk == nblk - 1 && (orig & 255)) n = (u16)(orig & 255);
				mp_seg = segtab[blk >> 6]; mp_off = (u16)(blk & 63) << 8; mp_n = n;
				mp_rd();
				for (k = 0; k < n; k++) {
					u8 bb = mp_buf[k];
					crc = (u16)(crc_tab[(crc ^ bb) & 15] ^ (crc >> 4));
					crc = (u16)(crc_tab[(crc ^ (bb >> 4)) & 15] ^ (crc >> 4));
				}
			}
			cblk = 0xFFFF;      /* mp_buf foi reutilizado */
			puts_("CRC16 "); puthex16(crc);
			if (crc != crc_h) { puts_(" MISMATCH, expected "); puthex16(crc_h); crlf(); return 1; }
			puts_(" ok"); crlf();
		}
#else
		if (cmode) fail("CRC check is not in this build.");
#endif
	} else {
		/* carga: 2 registros de 128 B -> mp_buf -> segmento (relê desde o inicio) */
		fcb[0x20] = 0;
		chunks = (u16)((fsize + 255UL) >> 8);
		puts_("Loading ");
		for (c = 0; c < chunks; c++) {
			bdos(0x1A, (u16)mp_buf); bdos(0x14, 0x5C);
			bdos(0x1A, (u16)(mp_buf + 128)); bdos(0x14, 0x5C);
			mp_seg = segtab[c >> 6]; mp_off = (u16)(c & 63) << 8; mp_n = 256;
			mp_wr();
			if ((c & 63) == 63) putch('.');
		}
		bdos(0x10, 0x5C);
		crlf();
	}
	bdos(0x1A, 0x80);
	cblk = 0xFFFF;
	fsize = total;

	if (getb(0) == 'Y' && getb(1) == 'M' && getb(2) == '3' && (getb(3) == '!' || getb(3) == 'b')) {
		/* YM3 / YM3b: sem cabecalho; 14 planos intercalados a partir do byte 4; o YM3b traz o quadro de laco
		   (little endian) nos 4 ultimos bytes. Clock 2 MHz e 50 Hz sao SUPOSICOES: o formato nao tem esses campos (AJUSTES Y15). */
		u8 ext = (getb(3) == 'b') ? 4 : 0;
		if (fsize < 4UL + ext + 14) { fail("File too short."); return 1; }
		nf = (fsize - 4 - ext) / 14;
		clock = 2000000UL; rate = 50;
		data_off = 4; nframes = nf;
		loopf32 = 0;
		if (ext) loopf32 = ((u32)getb(fsize - 1) << 24) | ((u32)getb(fsize - 2) << 16) | ((u32)getb(fsize - 3) << 8) | getb(fsize - 4);
		puts_("Title : (YM3 has no title)"); crlf();
		np = 14; fxfmt = 2; fm_np = 14;
	} else {
		static const char tail[] = "LeOnArD!";
		if (!(getb(0) == 'Y' && getb(1) == 'M' && getb(3) == '!' && (getb(2) == '5' || getb(2) == '6'))) {
			puts_("Unsupported format: ");
			for (i = 0; i < 4; i++) { u8 ch = getb(i); putch((ch >= 32 && ch < 127) ? ch : '?'); }
			puts_(" (plays YM3, YM3b, YM5 and YM6 only)"); crlf();
			return 1;
		}
		for (i = 0; i < 8; i++)
			if (getb(4 + i) != (u8)tail[i]) { fail("Bad YM header."); return 1; }
	nf = rd32(12); attr = rd32(16); nd = rd16(20); ndrums = nd;
	clock = rd32(22); rate = rd16(26); loopf32 = rd32(28); skip = rd16(32);
	if (clock == 0 || rate == 0 || nf == 0) { fail("Bad header."); return 1; }
	if (!(attr & 1)) { fail("Non-interleaved files not supported."); return 1; }
	if (!noeffect && ndrums) dd_preload(34UL + skip, ndrums, attr, fsize);
	p = 34UL + skip;
	while (nd--) {
		if (p + 4 > fsize) { fail("Truncated file."); return 1; }
		p += 4 + rd32(p);
	}
	if (p >= fsize) { fail("Truncated file."); return 1; }
	puts_("Title : "); p = skipstr(p, fsize, 1); crlf();
	puts_("Author: "); p = skipstr(p, fsize, 1); crlf();
	p = skipstr(p, fsize, 0);
	data_off = p; nframes = nf;
	if (p + 14UL * nf > fsize) { fail("Truncated file."); return 1; }
		/* r14/r15 (contagens do timer dos efeitos): so se o arquivo tem os 16 planos */
		np = 14; fxfmt = 2;
		if (p + 16UL * nf <= fsize) { np = 16; fxfmt = (getb(2) == '6') ? 1 : 0; }
		fm_np = np;
		if (noeffect) fxfmt = 2;
	}                          /* fim do ramo YM5/YM6 */
	if (nf > 65535UL) { fail("Song has more than 65535 frames."); return 1; }
	for (i = 0; i < np; i++) plane_off[i] = data_off + (u32)i * nframes;
	loopf = (loopf32 < nf) ? (long)loopf32 : 0;

	vdp = (RG9SAV & 2) ? 50 : 60;
	if (force) vdp = force;
	if (showinfo) {
		puts_("Frames: "); putu(nf); puts_("  rate: "); putu(rate); puts_(" Hz  clock: "); putu(clock);
		puts_(" Hz  length: "); putu(nf / rate); puts_(" s"); crlf();
		puts_("Video : "); putu(vdp); puts_(force ? " Hz (forced)" : " Hz (from VDP R9)");
		puts_("  mapper: "); putu(nsegs); puts_(" seg"); crlf();
		if (fxfmt < 2) { puts_("Effects: SID/Sinus-SID approximated (pitch only); /N = off"); crlf(); }
	}

	ratio_init(clock);
#ifndef YM_NOTEST
	if (tmode) { run_test(vdp); return 0; }
#else
	if (tmode) { fail("Test mode is not in this build."); return 1; }
#endif

#ifndef YM_NOPLAY
	g_rate = rate; split_ms((u16)(nf / rate), &tm, &ts); show_play(0); crlf(); sec_next = g_rate;   /* "Playing" fica ACIMA de "Press any key"; as atualizacoes sobem duas linhas (ESC A) */
	play_up = 1;
#endif
	puts_("Press any key to stop."); crlf();
	/* musica com digidrum: modo de varredura (sem interrupcoes), ver fastmath.s */
	pollmode = (!noeffect && fxfmt < 2 && dd_any);
	dd_enable = pollmode;
	ratio_init(clock);
	if (pollmode) { while (fm_keys()) ; fm_pollinit(); mp_noei = 1; }
	f = 0; adv = 0;
	seek(0);
	play_frame(0);
	last = jif();
	for (;;) {
		if (pollmode) fm_vpoll();                 /* le/limpa o flag de quadro e conta o JIFFY; o fm_burst tambem conta o JIFFY quando o encontra */
		now = jif();
		if (now == last) { if (pollmode && dd_active) drum_burst(); continue; }
		adv += (u16)(now - last) * rate;
		last = now;
		if (adv >= vdp) {
			f += adv / vdp; adv %= vdp;
			if (f >= (long)nframes) {
				while (f >= (long)nframes) f = f - (long)nframes + loopf;
				seek(f);
				sec_next = 0;                      /* depois do laco o decorrido recomeca no quadro de laco */
			}
			play_frame((u16)f);
			#ifndef YM_NOPLAY
if (f >= sec_next) {                   /* uma vez por segundo: reescreve o tempo (no modo de varredura o BDOS pode religar as interrupcoes) */
				sec = (u16)f / g_rate; show_play(sec); sec_next = (long)(sec + 1) * g_rate;   /* f <= 65535: divisao de 16 bits (a de long com sinal pesava ~400 B) */
				if (pollmode) fm_pollinit();
			}
#endif
			if (pollmode) { if (fm_keys()) break; }
			else if (bdos(0x0B, 0) != 0) { bdos(0x08, 0); break; }
		}
	}
	if (pollmode) { while (fm_keys()) ; mp_noei = 0; fm_pollend(); }
	silence();
	return 0;
}

int main(void)
{
	u8 r = run(), i;
	for (i = 0; i < nsegs; i++) mp_free(segtab[i]);
	return r;
}
