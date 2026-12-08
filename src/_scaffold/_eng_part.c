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
