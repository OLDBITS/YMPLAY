/* YMSXTARI - V4: tocador de .ym (YM3/YM3b/YM5/YM6) para MSX2 com tela SCREEN 1 e lista de reproducao.
   MOTOR = o da V3.4 (YMPLAY2, aprovado) sem o texto da linha de comando; BROWSE e PLAYER = telas novas. Um unico .COM.
   Mensagens em ingles. Decisoes: AJUSTES.TXT (Y36..Y39). */
#define DOSIO_NOPUTU
#include "scr.h"
#include "ym.h"
#ifdef PAD
const unsigned char pad_blk[PAD] = { 0x55 };      /* Ajuste #115 / teste T2: enche o inicio do codigo para empurrar lh5_out, fill, seek e eng_open2 (quem chama a mapper) para alem de 8000h; NUNCA entra numa candidata */
#endif
#include "dosio.h"
#include "lh5.h"
#include "eng.h"                  /* buffers do motor e a interface com os overlays de PCM (Y246) */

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
#ifdef LAYOUT_NEW
extern u16 code_s, code_l;              /* inicio e tamanho do codigo (layout.s) */
#endif
extern u8 mp_buf[256];

__sfr __at (0xA0) PSG_A;
__sfr __at (0xA1) PSG_D;
volatile __at (0xFC9E) u16 JIFFY;
__at (0x005C) u8 fcb[36];

static u8 nsegs;

/* ---------- acesso byte a byte ao arquivo na mapper (so o cabecalho) ---------- */
u16 cblk = 0xFFFF;
u8 getb(u32 pos)
{
	u16 blk = (u16)(pos >> 8);
	if (blk != cblk) {
		mp_seg = segtab[blk >> 6]; mp_off = (u16)(blk & 63) << 8; mp_n = 256;
		mp_rd();
		cblk = blk;
	}
	return mp_buf[(u8)pos];
}
u16 rd16(u32 p) { return ((u16)getb(p) << 8) | getb(p + 1); }
u32 rd32(u32 p)
{
	return ((u32)getb(p) << 24) | ((u32)getb(p + 1) << 16) | ((u32)getb(p + 2) << 8) | getb(p + 3);
}

/* ---------- 14 cursores: pb[k] guarda 64 quadros do registrador k, a partir do quadro cur_s[k] ---------- */
extern u16 lh5_left[];                              /* 2038 B do lh5, livres depois de descompactar: servem de buffers dos cursores (1024 B) */
#define pb ((u8 (*)[64])lh5_left)                    /* pb[k][i]: 16 cursores de 64 B */
/* cur_s[16] (long) e cs8[16] (byte baixo de cur_s: indice = (u8)f - cs8[k]) ficam na pagina 3 (macros acima) */
static long next_refill;
static u16 next16;               /* next_refill limitado a 16 bits (nframes <= 65535): teste rapido por quadro */
u32 nframes, data_off;
static long loopf;
u8 np = 14;                 /* planos com cursor: 14, ou 16 se o arquivo tem r14/r15 */
/* plane_off[16] (u32): pagina 3 */
u8 fxfmt = 2;               /* codificacao dos efeitos: 0 = YM5 (layout do YM4), 1 = YM6, 2 = sem efeitos (YM3, ou arquivo sem r14/r15) */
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
			if (e == 0) { type = 1; prm = vol & 15; }                 /* SID do YM5: volume da PROPRIA voz, como o StSound (Ajuste #16) */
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
/* dd_off[16], dd_len[16] (u16): pagina 3; maximo de amostras num arquivo do corpus = 16 (medido) */
static u8 dd_active, dd_enable, dd_voice, dd_any, pollmode;

/* ---------- OPL4 (MoonSound): digidrum pelo PCM do YMF278B (EXP05, AJUSTES Y179/Y180) ----------
   Com OPL4 e SRAM presentes, as amostras tambem vao (8 bits com sinal) para a SRAM do cartao e o digidrum vira um key-on por amostra: sem varredura (pollmode),
   sem buracos, interrupcoes ligadas e interface normal. Sem OPL4 vale o caminho do PSG de sempre. Registradores: EXP02..EXP04 (AJUSTES Y171..Y178). */
extern void o_wr(u8 reg, u8 val);
extern u8 o_rd(u8 reg);
extern void o_fm2(u8 reg, u8 val);

#define OPL_DATA  0x200100UL     /* amostras, cada uma seguida de 16 B de silencio para onde o laco aponta */
#ifndef OPL_TL
#define OPL_TL    24             /* atenuacao do PCM em passos de 0,375 dB: 24 = -9 dB; o usuario achou YMSXT24 (K=4) igual ao PSG no nivel e MUITO proximo no timbre (Y187/Y188); 0 dB soava alto e abafado */
#endif
#ifndef OPL_K
#define OPL_K     4              /* cada amostra e gravada K vezes (1, 2, 4 ou 8) e tocada K vezes mais rapido: a interpolacao so suaviza 1/K de cada degrau (SUPOSICAO, Y181) */
#endif
#if OPL_K == 1
#define OPL_KS 0
#elif OPL_K == 2
#define OPL_KS 1
#elif OPL_K == 4
#define OPL_KS 2
#else
#define OPL_KS 3
#endif
u8 opl_ok; static u8 opl_use, dd_left, want_opl;   /* want_opl: 0 = padrao: tudo pelo PSG, como na C36 (Y222; o /P foi removido e e ignorado); /O liga want_opl e want_all */
static u16 opl_fps;              /* quadros de musica por segundo (song_rate), para a duracao da amostra */
static const u8 opl_lin[16] = { 0, 1, 2, 3, 5, 6, 9, 12, 18, 24, 36, 49, 73, 103, 165, 255 };   /* tabela de volume do YM2149 (62..32767) * 255 / 32767 */
void opl_addr(u32 a) { o_wr(3, (u8)((u8)(a >> 16) & 0x3F)); o_wr(4, (u8)(a >> 8)); o_wr(5, (u8)a); }
u8 opl_detect(void)
{
	u8 r;
	o_fm2(5, 3);                                     /* liga a parte de onda */
	r = o_rd(2);
	if ((r & 0xE0) != 0x20) { o_fm2(5, 0); return 0; }
	o_wr(2, 1); opl_addr(OPL_HDR); o_wr(6, 0x5A); opl_addr(OPL_HDR); r = o_rd(6); o_wr(2, 0);
	if (r != 0x5A) { o_fm2(5, 0); return 0; }       /* sem SRAM que grave de volta */
	o_wr(0xF8, 63); o_wr(0xF9, 0);                  /* mistura como no MIDPLAY4: FM mudo (F8h = 63) e PCM a 0 dB nos DOIS lados (F9h = 0); o estado inicial desses registradores nao e garantido (Y192) */
	return 1;
}
static void opl_silence(void) { u8 c; for (c = 0; c < 3; c++) o_wr(0x68 + c, 0); }
static void opl_off(void) { if (!opl_ok) return; opl_silence(); o_wr(0xF8, 27); o_wr(2, 0); o_fm2(5, 0); opl_ok = 0; }     /* F8h = 27: o valor padrao que o MIDPLAY4 restaura */
/* grava a amostra i (len bytes a partir de p no arquivo) na SRAM, cada byte repetido OPL_K vezes (degraus duros, Y181), e o cabecalho de 12 B; *oa = proximo endereco livre */
static void opl_put(u8 i, u32 p, u16 len, u32 attr, u32 *oa)
{
	u16 k, L = len, e, ll;
	u32 start = *oa, n;
	u8 b, j, mean = 0;
	if ((u32)(L + 16) * OPL_K > 65535UL) L = (u16)(65535UL / OPL_K - 16);      /* o cabecalho guarda o comprimento em 16 bits: corta o fim */
	n = (u32)(L + 16) * OPL_K;
	if (attr & 4) {                                  /* 4 bits = nivel de volume do PSG -> amplitude linear, sem o nivel medio (SUPOSICAO) */
		u32 sum = 0;
		for (k = 0; k < L; k++) sum += opl_lin[getb(p + k) & 15];
		mean = (u8)(sum / L);
	}
	o_wr(2, 1);
	opl_addr(start);
	for (k = 0; k < L; k++) {
		b = (u8)getb(p + k);
		if (attr & 4) b = (u8)(opl_lin[b & 15] - mean);
		else if (!(attr & 2)) b ^= 0x80;             /* sem sinal -> com sinal */
		for (j = 0; j < OPL_K; j++) o_wr(6, b);
	}
	for (k = 0; k < 16 * OPL_K; k++) o_wr(6, 0);
	opl_addr(OPL_HDR + 12UL * i);
	e = (u16)(0 - n);
	ll = (u16)(L * OPL_K);
	o_wr(6, (u8)((u8)(start >> 16) & 0x3F));         /* formato 8 bits + endereco inicial */
	o_wr(6, (u8)(start >> 8)); o_wr(6, (u8)start);
	o_wr(6, (u8)(ll >> 8)); o_wr(6, (u8)ll);         /* laco = inicio + L*K (a cauda silenciosa) */
	o_wr(6, (u8)(e >> 8)); o_wr(6, (u8)e);           /* fim = -n */
	o_wr(6, 0); o_wr(6, 0xF0); o_wr(6, 0); o_wr(6, 0x0F); o_wr(6, 0);   /* LFO, AR 15 / D1R 0, DL 0 / D2R 0, RC 0 / RR 15, AM */
	o_wr(2, 0x10);                                   /* banco de cabecalhos 4 (200000h), sem acesso a memoria */
	*oa = start + n;
}static void opl_start(u8 num, u8 voice, u8 pd, u8 cnt)
{
	u32 r, q, d;
	signed char oct = 0;
	u16 fn;
	u8 ch = voice - 1;
	r = 2457600UL / ((u16)divt[pd] * cnt);           /* taxa da amostra em Hz */
	if (r > 60000UL) r = 60000UL;
	q = (r << 16) / 44100UL;                         /* taxa / 44100 em 1/65536; o OPL4 toca 44100 * 2^oitava * (1024 + F) / 1024 */
	while (q >= 131072UL) { q >>= 1; oct++; }
	while (q < 65536UL && oct > -7) { q <<= 1; oct--; }
	fn = (q > 65536UL) ? (u16)(((q - 65536UL) * 1024UL) >> 16) : 0;
	if (fn > 1023) fn = 1023;
	oct += OPL_KS + 1;                               /* K vezes mais rapido (amostra repetida K vezes) e +1: o chip toca 44100 * 2^(oct-1) * (1 + fn/1024) (medido no EXP08; ate a C34 estava UMA OITAVA ABAIXO) */
	o_wr(0x68 + ch, 0);                              /* key-off antes: sem isso um key-on com o canal ainda ligado nao reinicia a amostra */
	o_wr(0x20 + ch, (u8)(((fn & 0x7F) << 1) | 1));   /* F-number baixo + bit 8 do numero da onda (ondas 384+) */
	o_wr(8 + ch, (u8)(0x80 + num));                  /* numero da onda (carrega o cabecalho) */
	o_wr(0x38 + ch, (u8)(((u8)oct << 4) | ((fn >> 7) & 7)));
	o_wr(0x50 + ch, (u8)((OPL_TL << 1) | 1));
	o_wr(0x68 + ch, 0x80);                           /* key-on, pan central */
	d = ((u32)dd_len[num] * opl_fps + r - 1) / r + 1;
	dd_left = (d > 255) ? 255 : (u8)d;               /* quadros de musica em que a voz do PSG fica muda */
	dd_voice = ch; dd_active = 1;
}

#ifdef DD_LOG
/* Ajuste #17 versao B: amplitude linear (0..255) -> nivel 0..15 do PSG pela tabela de volume do YM2149 (62,161,265,377,580,774,1155,1575,2260,3088,4570,6233,9330,13187,21220,32767 / 32767 * 255),
   escolhendo o nivel MAIS PROXIMO: nivel = numero de limiares <= a (limiar i = ponto medio entre os niveis i e i+1) */
static const u8 dd_thr[15] = { 1, 2, 3, 4, 6, 8, 11, 15, 21, 30, 43, 61, 88, 134, 210 };
#endif
static void dd_preload(u32 p, u16 nd, u32 attr, u32 limit)
{
	u16 i, off = 0;
	u32 len, k, oa = OPL_DATA;
	u8 b;
	opl_ok = want_opl ? opl_detect() : 0;
	if (opl_ok) scr_text(22, 0, "Loading samples ...", 32, 1);          /* a carga das amostras na SRAM leva ate ~10 s nos arquivos maiores (openMSX): avisa na linha 22 (o play_loop a limpa) */
	for (i = 0; i < 16; i++) { dd_off[i] = 0; dd_len[i] = 0; }
	if (nd > 16) nd = 16;
	for (i = 0; i < nd; i++) {
		len = rd32(p); p += 4;
		if (len && p + len <= limit && off + len <= 8192UL) {
			dd_off[i] = off; dd_len[i] = (u16)len; dd_any = 1;
			for (k = 0; k < len; k++) {
				b = getb(p + k);
				if (attr & 4) b &= 15;
				else {
#ifdef DD_LOG
					u8 j = 0; if (attr & 2) b += 128; while (j < 15 && b >= dd_thr[j]) j++; b = j;
#else
					if (attr & 2) b += 128; b >>= 4;
#endif
				}
				lh5_dtext[off + (u16)k] = b;
			}
			if (opl_ok) opl_put((u8)i, p, (u16)len, attr, &oa);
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
	if (opl_use) { opl_start(num, voice, pd, cnt); return; }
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
		if (opl_use) { o[8 + v] = 0; if (dd_left) dd_left--; else dd_active = 0; }     /* PCM do OPL4: a voz do PSG fica muda ate a amostra acabar */
		else o[8 + v] = fm_dlast;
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
/* ---------- /O: TUDO PELO OPL4 (Y213/Y215) ----------
   Os registradores do AY de cada quadro viram canais de PCM do OPL4 e o PSG fica MUDO. Tom = laco de onda quadrada de 32 amostras (canais 8..10),
   ruido = laco de ruido de 2048 amostras (canais 11..13; os canais 0..2 ficam com o digidrum); altura pelo periodo do AY (f = clock / (16 * periodo)),
   volume do AY (4 bits, log) -> atenuacao TL; silencio = key-off. O envelope do AY e calculado POR QUADRO (aproximacao: a 50 Hz nao acompanha envelopes
   rapidos). PROTOTIPO: so o ouvido do usuario julga o resultado. */
#define AY_CH   8
#ifndef AY_TL0
#define AY_TL0  0                /* C39 (Y223): era 4 (ganho no /O pedido pelo usuario: OPL4 ~5 dB abaixo do PSG no Expert 3). Antes: atenuacao do volume 15: MEDIDO no openMSX (tom puro, volume 15): PSG RMS 235 x OPL4 com TL 24 = 97 (-7,7 dB) => 24 - 20 = 4 */
#endif
static const u8 ay_dtl[16] = { 145, 123, 112, 103, 93, 87, 77, 70, 62, 55, 46, 38, 29, 21, 10, 0 };   /* 20*log10(tabela do YM2149 / 32767) / 0,375 dB */
u8 want_all; static u8 ay_on, ay_loaded, ay_run, ay_sh, ay_nper;
static signed char ay_lvl, ay_dir;
static u8 ay_tl[6];                /* 127 = canal em key-off */
static u16 ay_per[3];
static u8 ay_curn[3];                /* indice (0..6) da onda quadrada em uso por voz: N = 16 << indice amostras por periodo (Y239) */
static const u16 ay_thr[6] = { 81, 163, 325, 649, 1299, 2598 };   /* periodo do AY a partir do qual a onda maior cabe: N <= periodo * 0,394 (taxa <= 44100 Hz) */
static u32 ay_k, ay_ek, ay_acc;

static void ay_hdr(u8 i, u8 hi, u8 mid, u8 eh, u8 el)    /* cabecalho da onda 384+i: 8 bits, inicio hi:mid:00, laco = inicio, fim = eh:el (complemento de 2) */
{
	opl_addr(OPL_HDR + 12UL * i);
	o_wr(6, hi); o_wr(6, mid); o_wr(6, 0);
	o_wr(6, 0); o_wr(6, 0);
	o_wr(6, eh); o_wr(6, el);
	o_wr(6, 0); o_wr(6, 0xF0); o_wr(6, 0); o_wr(6, 0x0F); o_wr(6, 0);
}
static void ay_load(void)
{
	u16 k, lf = 0xACE1, n;
	u8 s;
	o_wr(2, 1);
	for (s = 0; s < 7; s++) {                        /* quadradas de 16 a 1024 amostras em 211000h + s*400h: a mais longa que deixa a taxa <= 44100 Hz mantem os agudos (a interpolacao do OPL4 suaviza as bordas quando a taxa e baixa) */
		opl_addr(0x211000UL + ((u32)s << 10));
		n = (u16)16 << s;
		for (k = 0; k < n; k++) o_wr(6, (u8)((k < (n >> 1)) ? 0x7F : 0x81));
	}
	opl_addr(0x210100UL);
	for (k = 0; k < 2048; k++) { lf = (lf >> 1) ^ ((lf & 1) ? 0xB400 : 0); o_wr(6, (u8)((lf & 1) ? 0x7F : 0x81)); }
	for (s = 0; s < 7; s++) {
		n = (u16)16 << s;
		ay_hdr((u8)(16 + s), 0x21, (u8)(0x10 + 4 * s), (u8)((0 - n) >> 8), (u8)(0 - n));
	}
	ay_hdr(23, 0x21, 0x01, 0xF8, 0x00);
	o_wr(2, 0x10);
}
static void ay_mute(void)
{
	u8 c;
	for (c = 0; c < 6; c++) if (ay_tl[c] != 127) { o_wr(0x68 + AY_CH + c, 0); ay_tl[c] = 127; }
}
static void ay_start(void)
{
	u8 c;
	o_wr(2, 0x10);
	for (c = 0; c < 6; c++) {
		o_wr(0x68 + AY_CH + c, 0);
		o_wr(0x20 + AY_CH + c, 1);                       /* bit 8 do numero da onda */
		o_wr(8 + AY_CH + c, (u8)(0x80 + (c < 3 ? 17 : 23)));      /* tom: quadrada de 32 (indice 1) ate a 1a troca; ruido: onda 23 */
		ay_tl[c] = 127;
		if (c < 3) { ay_per[c] = 0; ay_curn[c] = 1; }
	}
	ay_nper = 0; ay_run = 0; ay_lvl = 15; ay_dir = 0; ay_sh = 0; ay_acc = 0;
}
static void ay_warm(void)                                /* Y239: o 1o key-on de cada canal depois de gravar a SRAM sai com a ALTURA ERRADA (medido, EXP12): key-on mudo e curto em cada canal antes da musica */
{
	u8 c;
	volatile u16 d;
	for (c = 0; c < 14; c++) {                         /* canais 0..2 (digidrum) e 8..13 (AY) */
		if (c >= 3 && c < 8) continue;
		o_wr(0x68 + c, 0); o_wr(8 + c, 0x91); o_wr(0x20 + c, 1); o_wr(0x38 + c, 0x10); o_wr(0x50 + c, 0xFF); o_wr(0x68 + c, 0x80);
	}
	for (d = 0; d < 6000; d++) ;
	for (c = 0; c < 14; c++) { if (c >= 3 && c < 8) continue; o_wr(0x68 + c, 0); }
	for (d = 0; d < 3000; d++) ;
	ay_start();                                         /* restaura as ondas/key-off dos canais do AY */
}
static void ay_pitch(u8 ch, u32 q)                       /* q = taxa de reproducao / 44100 em 1/65536 */
{
	signed char oc = 0;
	u16 fn;
	while (q >= 131072UL) { q >>= 1; oc++; }
	while (q < 65536UL) { q <<= 1; oc--; }
	oc++;                                            /* MEDIDO (EXP08): o chip toca 44100 * 2^(oct-1) * (1 + fn/1024), oct = expoente + 1 */
	if (oc > 7) { oc = 7; q = 131071UL; } else if (oc < -7) { oc = -7; q = 65536UL; }
	fn = (u16)(((q - 65536UL) * 1024UL) >> 16);
	o_wr(0x20 + ch, (u8)(((fn & 0x7F) << 1) | 1));
	o_wr(0x38 + ch, (u8)(((u8)oc << 4) | ((fn >> 7) & 7)));
}
static void ay_vol(u8 i, u8 tl)                          /* tl >= 127 = silencio (key-off) */
{
	u8 ch = AY_CH + i;
	if (tl >= 127) { if (ay_tl[i] != 127) { o_wr(0x68 + ch, 0); ay_tl[i] = 127; } return; }
	if (tl != ay_tl[i]) {
		o_wr(0x50 + ch, (u8)((tl << 1) | 1));
		if (ay_tl[i] == 127) o_wr(0x68 + ch, 0x80);       /* key-on, pan central */
		ay_tl[i] = tl;
	}
}
static void ay_estep(void)                               /* um passo do envelope do AY (formas 0..15 pelos bits C, A, Alt, Hold) */
{
	ay_lvl += ay_dir;
	if (ay_lvl > 15 || ay_lvl < 0) {
		if (!(ay_sh & 8)) { ay_lvl = 0; ay_run = 0; }
		else if (ay_sh & 1) { ay_lvl = (ay_sh & 2) ? (ay_dir > 0 ? 0 : 15) : (ay_dir > 0 ? 15 : 0); ay_run = 0; }
		else if (ay_sh & 2) { ay_dir = (signed char)-ay_dir; ay_lvl = (ay_dir > 0) ? 0 : 15; }
		else ay_lvl = (ay_dir > 0) ? 0 : 15;
	}
}
static void ay_env(const u8 *o)
{
	u16 pe;
	u32 n;
	if (o[13] != 0xFF) {
		ay_sh = o[13] & 15; ay_run = 1; ay_acc = 0;
		ay_dir = (ay_sh & 4) ? 1 : -1; ay_lvl = (ay_sh & 4) ? 0 : 15;
	}
	if (!ay_run) return;
	pe = ((u16)o[12] << 8) | o[11];
	if (!pe) pe = 1;
	ay_acc += ay_ek / pe;
	n = ay_acc >> 8; ay_acc &= 255;
	if (n > 64) n = 64;
	for (; n && ay_run; n--) ay_estep();
}
static void ay_frame(const u8 *o)
{
	u8 c, v, n, s;
	u16 per;
	ay_env(o);
	for (c = 0; c < 3; c++) {
		per = ((u16)(o[2 * c + 1] & 15) << 8) | o[2 * c];
		if (!per) per = 1;
		for (s = 0; s < 6 && per >= ay_thr[s]; s++) ;           /* onda quadrada de N = 16 << s amostras: a maior com taxa <= 44100 Hz (Y239) */
		if (s != ay_curn[c] && ay_tl[c] == 127) { ay_curn[c] = s; o_wr(8 + AY_CH + c, (u8)(0x91 - 1 + s)); ay_per[c] = 0; }      /* troca so com o canal mudo (antes do key-on) */
		if (per != ay_per[c]) { ay_pitch(AY_CH + c, (ay_k << (7 + ay_curn[c])) / per); ay_per[c] = per; }
		v = o[8 + c];
		v = (v & 0x10) ? (u8)ay_lvl : (u8)(v & 15);
		ay_vol(c, (o[7] & (1 << c)) ? 127 : (u8)(AY_TL0 + ay_dtl[v]));
		ay_vol((u8)(3 + c), (o[7] & (8 << c)) ? 127 : (u8)(AY_TL0 + ay_dtl[v]));
	}
	n = o[6] & 31;
	if (!n) n = 1;
	if (n != ay_nper) { for (c = 0; c < 3; c++) ay_pitch(AY_CH + 3 + c, (ay_k << 3) / n); ay_nper = n; }
}
/* O motor do YMT1/YMT2 e o overlay pcmy.c (Y246): ligado em C000h, chamado pela tabela de saltos (eng.h). */
u8 ymt_on, ymt_ver, mix_on; u16 mix_f0;
static void play_frame(u16 f)
{
	if (ymt_on) { PCMY_FRAME(f); return; }
	if (mix_on) { PCMM_FRAME(f); return; }
	ensure16(f);
	calc_fast(f, fm_o);
	if (fxfmt < 2) fx_apply(fm_o);
	if (ay_on) ay_frame(fm_o); else fm_write();
}
static void silence(void) { psg(8, 0); psg(9, 0); psg(10, 0); psg(7, 0xB8); if (opl_ok) opl_silence(); if (ay_on) ay_mute(); }

u16 jif(void)
{
	u16 a = JIFFY, b;
	while ((b = JIFFY) != a) a = b;
	return a;
}

/* ====================== V4 (YMSXTARI): MOTOR + telas ====================== */

/* ---------- texto da musica (copiado do cabecalho YM5/YM6) ---------- */
/* ttl[32], aut[32], cmt[32]: pagina 3 (macros no inicio do arquivo) */
u8 fmt_ch;                    /* '3', 'b', '5' ou '6' */
u16 song_rate;                /* quadros por segundo do arquivo */
u32 song_clock;               /* clock do PSG do arquivo */
static u8 song_vdp;                  /* 50 ou 60 (taxa real do video) */

u32 skipcp(u32 p, u32 lim, char *d)
{
	u8 c, n = 0;
	while (p < lim && (c = getb(p++)) != 0)
		if (n < 31) d[n++] = (char)((c >= 32 && c < 127) ? c : '?');
	d[n] = 0;
	return p;
}

/* ---------- LHA: entrada pelo FCB, saida nos segmentos; progresso na linha 22 da tela ---------- */
/* inbuf[128]: pagina 3 */
u16 inpos;                  /* globais: lh5fast.s (Y254) */
u32 inrem;
static u32 outpos;
static u32 dc_next, dc_step;       /* limite (em bytes) do proximo percentual e passo (total / 100) */
static u8 dc_rem, dc_acc, dc_pct;  /* resto (total % 100) e acumulador: o limite avanca sem multiplicar nem dividir */
static u16 dc_t;                   /* JIFFY da ultima atualizacao */
u8 over;                   /* global: lh5fast.s (Y254) */                    /* bytes pedidos alem do fim do fluxo: validos ate 2, truncados muito mais (AJUSTES Y13) */
/* ob[34]: pagina 3 */

static void st_pct(const char *label, u8 pct)     /* "<label>XXX%" na linha 22 */
{
	u8 i = 0, label0 = (u8)label[0];
	while (*label) ob[i++] = *label++;
	i += put_u(ob + i, pct);
	ob[i++] = '%'; ob[i] = 0;
	scr_text(22, 0, ob, 32, (u8)(label0 == 'D' ? 2 : 1));      /* "Decrunching" em verde (Ajuste #80) */
}
static u8 key_abort(void)               /* F4 ou ESC pressionados agora (Ajuste #25: abortar descompactacao/erro) */
{
	kb_rd();
	return (kb_rows[3] & 0x04) != 0;
}

static u8 is_mix;                       /* o arquivo descompactado comeca por MIX1 (Ajuste #75: rejeitar no 1o bloco) */
static u8 key_hit(void)                 /* ha tecla no buffer da BIOS (GETPNT != PUTPNT): um toque curto nao se perde (Ajuste #75) */
{
	return *(volatile u16 *)0xF3F8 != *(volatile u16 *)0xF3FA;
}

u8 lh5_in(void)
{
	if (inrem == 0) { if (over < 255) over++; return 0; }
	if (inpos == 128) { bdos(0x14, 0x5C); inpos = 0; if (key_hit()) lh5_abort = 1; }
	inrem--;
	return inbuf[inpos++];
}

void lh5_out(const u8 *p, u16 n)
{
	if (outpos == 0 && n >= 4) {                                  /* 1o bloco: recusar ja o que nao e YM3!/YM3b/YM5!/YM6! (Y150; antes so o MIX1) */
		if (!want_all && *(const u16 *)p == 0x494D && ((const u16 *)p)[1] == 0x3158) { is_mix = 1; lh5_abort = 1; return; }
		if (p[0] == 'Y' && p[1] == 'M' && p[2] == 'T' && (p[3] == '1' || p[3] == '2')) { if (!want_all) { is_mix = 1; lh5_abort = 1; return; } }
		else if (!(p[0] == 'M' && p[1] == 'I' && p[2] == 'X' && p[3] == '1') && !(p[0] == 'Y' && p[1] == 'M' && ((p[2] == '3' && (p[3] == '!' || p[3] == 'b')) || ((p[2] == '5' || p[2] == '6') && p[3] == '!')))) { is_mix = 2; lh5_abort = 1; return; }
	}
	while (n) {
		u16 off = (u16)outpos & 0x3FFF;
		u16 ch = 256 - (off & 255);
		u16 sg = (u16)(outpos >> 14);
		if (ch > n) ch = n;
		mp_seg = segtab[sg]; mp_off = off; mp_n = ch; mp_src = (u16)p;
		mp_wrs();
		p += ch; n -= ch; outpos += ch;
		if (!((u16)outpos & 0x3FFF) && key_abort()) lh5_abort = 1;     /* a cada 16 KB descompactados */
		if (outpos >= dc_next) {
			while (outpos >= dc_next && dc_pct < 100) {    /* cruzou um ou mais percentuais (limite = k * total / 100, sem multiplicar) */
				dc_pct++;
				dc_next += dc_step; dc_acc += dc_rem;
				if (dc_acc >= 100) { dc_acc -= 100; dc_next++; }
			}
			if (dc_pct >= 100) dc_next = 0xFFFFFFFFUL;
			if (dc_pct >= 100 || (u16)(jif() - dc_t) >= 30) { dc_t = jif(); st_pct("Decrunching ... ", dc_pct); }
		}
	}
}

/* ---------- abrir / fechar uma musica (FCB em 005Ch preenchido pelo chamador) ---------- */
/* ---------- overlays de PCM (Y246): as imagens viajam na CAUDA do .COM (a partir do fim do codigo, alinhado a 256 B), sobre C000h; main() copia a cauda para a mapper ANTES de ovl_unpack,
   e eng_open2 traz o overlay certo para C000h quando abre um YMT/MIX1. Cada overlay tem PCM_SLOT bytes (eng.h). ---------- */
/* a cauda comeca na proxima pagina de 256 B depois do fim do codigo (layout.s: code_s + code_l) */
/* cabecalho de onda de 12 B e altura, usados pelos overlays de PCM (eng.h) */
void pcm_hdr(u8 slot, u32 a, u16 loopst, u16 endc)
{
	opl_addr(OPL_HDR + 12UL * slot);
	o_wr(6, (u8)((u8)(a >> 16) & 0x3F)); o_wr(6, (u8)(a >> 8)); o_wr(6, (u8)a);
	o_wr(6, (u8)(loopst >> 8)); o_wr(6, (u8)loopst);
	o_wr(6, (u8)(endc >> 8)); o_wr(6, (u8)endc);
	o_wr(6, 0); o_wr(6, 0xF0); o_wr(6, 0); o_wr(6, 0x0F); o_wr(6, 0);
}
void pcm_pitch(u8 ch, u16 f, u8 shift)    /* taxa = f * 2^shift: 44100 * 2^(oct-1) * (1 + fn/1024), sem divisao */
{
	u32 q = (u32)f + (((u32)f * 31856UL) >> 16);
	signed char oc = 0;
	u16 fn;
	while (q >= 131072UL) { q >>= 1; oc++; }
	while (q < 65536UL) { q <<= 1; oc--; }
	oc += (signed char)(1 + shift);
	if (oc > 7) { oc = 7; q = 131071UL; } else if (oc < -7) { oc = -7; q = 65536UL; }
	fn = (u16)((q - 65536UL) >> 6);
	o_wr(0x20 + ch, (u8)(((fn & 0x7F) << 1) | 1));
	o_wr(0x38 + ch, (u8)(((u8)oc << 4) | ((fn >> 7) & 7)));
}
static u8 pcm_seg;
static void pcm_stash(void)               /* cauda do .COM -> mapper */
{
	u8 *t = (u8 *)((((u16)code_s + code_l) + 255) & 0xFF00), *d;
	u16 k, j;
	for (k = 0; k < 2 * PCM_SLOT; k += 256) {
		d = mp_buf; for (j = 0; j < 256; j++) d[j] = t[k + j];
		mp_seg = pcm_seg; mp_off = k; mp_n = 256; mp_wr();
	}
}
static void pcm_ovl(u8 slot)              /* mapper -> C000h */
{
	u16 k;
	for (k = 0; k < PCM_SLOT; k += 256) { mp_seg = pcm_seg; mp_off = (u16)slot * PCM_SLOT + k; mp_n = 256; mp_dst = 0xC000 + k; mp_rdd(); }
}
static void eng_close(void)
{
	u8 i;
	for (i = 0; i < nsegs; i++) mp_free(segtab[i]);
	nsegs = 0; dd_any = 0; dd_active = 0; fxfmt = 2; np = 14; fm_np = 14; ndrums = 0; cblk = 0xFFFF; pollmode = 0; dd_enable = 0; opl_use = 0; ymt_on = 0; mix_on = 0;
}

static const char *eng_open2(void)
{
	u8 i, islha, lr;
	u32 fsize, p, attr, loopf32, nf, total, orig = 0, packed = 0, hs = 0, nl = 0;
	u16 nd, skip, chunks, c;

	nsegs = 0; dd_any = 0; dd_active = 0; fxfmt = 2; np = 14; fm_np = 14; ndrums = 0; cblk = 0xFFFF; pollmode = 0; dd_enable = 0; opl_use = 0;
	lh5_abort = 0; is_mix = 0;
	{ u8 *q = ENG_BASE; u16 z = ENG_LEN; while (z--) *q++ = 0; }       /* a faixa pode conter restos do overlay do BROWSE */
	kbuf_flush();
	ttl[0] = aut[0] = cmt[0] = 0;
	if (bdos(0x0F, 0x5C) != 0) return "Cannot open file.";
	fsize = ((u32)fcb[19] << 24) | ((u32)fcb[18] << 16) | ((u32)fcb[17] << 8) | fcb[16];
	if (fsize < 40) { bdos(0x10, 0x5C); return "File too short."; }
	fcb[0x20] = 0;
	bdos(0x1A, (u16)inbuf);
	if (bdos(0x14, 0x5C) != 0) { bdos(0x10, 0x5C); return "Cannot read file."; }

	/* LHA lh5 (cabecalho nivel 0)? tamanho descompactado = orig; senao o arquivo e a propria musica */
	islha = (inbuf[2] == '-' && inbuf[3] == 'l' && inbuf[4] == 'h');
	total = fsize;
	if (islha) {
		nl = inbuf[21];
		if (inbuf[5] != '5' || inbuf[6] != '-' || inbuf[20] != 0 || 24 + nl > 120) { bdos(0x10, 0x5C); return "Unsupported LHA archive."; }
		packed = ((u32)inbuf[10] << 24) | ((u32)inbuf[9] << 16) | ((u32)inbuf[8] << 8) | inbuf[7];
		orig = ((u32)inbuf[14] << 24) | ((u32)inbuf[13] << 16) | ((u32)inbuf[12] << 8) | inbuf[11];
		hs = inbuf[0] + 2UL;
		/* alguns arquivos tem tamanho do cabecalho/soma/tamanho compactado trocados por 'xx': ver AJUSTES Y12 */
		if (hs < 24 + nl || hs > 28 + nl) { hs = 24 + nl; packed = fsize - hs; }
		if (hs + packed > fsize) packed = fsize - hs;
		total = orig;
	}
	nsegs = (u8)((total + 16383UL) >> 14);
	if (total == 0 || total > 255UL * 16384UL || nsegs > mp_free_n) { bdos(0x10, 0x5C); nsegs = 0; return "Not enough mapper memory."; }
	for (i = 0; i < nsegs; i++) {
		segtab[i] = mp_alloc();
		if (mp_err) { bdos(0x10, 0x5C); nsegs = i; return "Segment allocation failed."; }
	}

	if (islha) {
		dc_step = orig / 100; dc_rem = (u8)(orig % 100); dc_acc = dc_rem; dc_next = dc_step; dc_pct = 0; dc_t = jif(); st_pct("Decrunching ... ", 0);
		inpos = (u16)hs; inrem = packed; outpos = 0; over = 0;
		lr = lh5_decode(orig);
		bdos(0x10, 0x5C);
		if (lh5_abort) return (is_mix == 1) ? "MIX1/YMT need /O (OPL4)." : is_mix ? "Unsupported (YM3/5/6 only)." : "Aborted.";
		if (lr || outpos != orig) return "Invalid compressed stream.";
		if (over > 3) return "Truncated archive.";
	} else {
		/* carga: 2 registros de 128 B -> mp_buf -> segmento (rel? desde o inicio) */
		fcb[0x20] = 0;
		chunks = (u16)((fsize + 255UL) >> 8);
		st_pct("Loading ... ", 0);
		for (c = 0; c < chunks; c++) {
			bdos(0x1A, (u16)mp_buf); bdos(0x14, 0x5C);
			bdos(0x1A, (u16)(mp_buf + 128)); bdos(0x14, 0x5C);
			mp_seg = segtab[c >> 6]; mp_off = (u16)(c & 63) << 8; mp_n = 256;
			mp_wr();
			if ((c & 63) == 63) { st_pct("Loading ... ", (u8)((u32)c * 100UL / chunks)); if (key_abort()) { bdos(0x10, 0x5C); return "Aborted."; } }
		}
		bdos(0x10, 0x5C);
	}
	bdos(0x1A, 0x80);
	cblk = 0xFFFF;
	fsize = total;

	ymt_on = 0; mix_on = 0;
	if (getb(0) == 'Y' && getb(1) == 'M' && getb(2) == 'T' && (getb(3) == '1' || getb(3) == '2')) {
		const char *oe;
		if (!want_all) return "YMT needs /O (OPL4).";
		pcm_ovl(0);                                        /* o overlay do YMT vem da mapper para C000h (a regiao e das tabelas do lh5 so durante a descompactacao, ja feita) */
		oe = PCMY_OPEN(fsize); if (oe) return oe;
		nf = nframes; loopf32 = 0;	} else if (getb(0) == 'M' && getb(1) == 'I' && getb(2) == 'X' && getb(3) == '1') {
		const char *oe;
		if (!want_all) return "MIX1 needs /O (OPL4).";
		pcm_ovl(1);
		oe = PCMM_OPEN(fsize); if (oe) return oe;
		nf = nframes; loopf32 = 0;
	} else if (getb(0) == 'Y' && getb(1) == 'M' && getb(2) == '3' && (getb(3) == '!' || getb(3) == 'b')) {
		/* YM3 / YM3b: sem cabecalho; 14 planos intercalados a partir do byte 4; o YM3b traz o quadro de laco (little endian) nos 4 ultimos bytes.
		   Clock 2 MHz e 50 Hz sao SUPOSICOES: o formato nao tem esses campos (AJUSTES Y15). */
		u8 ext = (getb(3) == 'b') ? 4 : 0;
		fmt_ch = (u8)getb(3);
		if (fsize < 4UL + ext + 14) return "File too short.";
		nf = (fsize - 4 - ext) / 14;
		song_clock = 2000000UL; song_rate = 50;
		data_off = 4; nframes = nf;
		loopf32 = 0;
		if (ext) loopf32 = ((u32)getb(fsize - 1) << 24) | ((u32)getb(fsize - 2) << 16) | ((u32)getb(fsize - 3) << 8) | getb(fsize - 4);
		np = 14; fxfmt = 2; fm_np = 14;
	} else {
		static const char tail[] = "LeOnArD!";
		if (!(getb(0) == 'Y' && getb(1) == 'M' && getb(3) == '!' && (getb(2) == '5' || getb(2) == '6'))) return "Unsupported (YM3/5/6 only).";
		fmt_ch = (u8)getb(2);
		for (i = 0; i < 8; i++)
			if (getb(4 + i) != (u8)tail[i]) return "Bad YM header.";
		nf = rd32(12); attr = rd32(16); nd = rd16(20); ndrums = nd;
		song_clock = rd32(22); song_rate = rd16(26); loopf32 = rd32(28); skip = rd16(32);
		if (song_clock == 0 || song_rate == 0 || nf == 0) return "Bad header.";
		if (!(attr & 1)) return "Non-interleaved files not supported.";
		if (ndrums) dd_preload(34UL + skip, ndrums, attr, fsize);
		p = 34UL + skip;
		while (nd--) {
			if (p + 4 > fsize) return "Truncated file.";
			p += 4 + rd32(p);
		}
		if (p >= fsize) return "Truncated file.";
		p = skipcp(p, fsize, ttl);
		p = skipcp(p, fsize, aut);
		p = skipcp(p, fsize, cmt);
		data_off = p; nframes = nf;
		if (p + 14UL * nf > fsize) return "Truncated file.";
		/* r14/r15 (contagens do timer dos efeitos): so se o arquivo tem os 16 planos */
		np = 14; fxfmt = 2;
		if (p + 16UL * nf <= fsize) { np = 16; fxfmt = (fmt_ch == '6') ? 1 : 0; }
		fm_np = np;
	}
	if (nf > 65535UL) return "Song has more than 65535 frames.";
	for (i = 0; i < np; i++) plane_off[i] = data_off + (u32)i * nframes;
	loopf = (loopf32 < nf) ? (long)loopf32 : 0;
	song_vdp = (RG9SAV & 2) ? 50 : 60;
	if (!ymt_on && !mix_on) ratio_init(song_clock);          /* ratio_init escreve fm_tab em C000h (area FMT): la fica o overlay de PCM (Y246) */
	return 0;
}

static const char *eng_open(void)
{
	const char *e = eng_open2();
	if (e) eng_close();
	return e;
}

/* ---------- o 'espectro' das 3 vozes e os medidores (atualizados a cada quadro, algumas linhas por vez) ---------- */
static u8 ui_tick, ui_row, ui_div;
void pcm_vu(u8 v, u8 vol, u16 rate)   /* YMT/MIX1: a tela le as 3 vozes de fm_o como se fossem do PSG: periodo ~ 1/taxa, mixer so tom, volume 0..15 */
{
	u16 p;
	fm_o[8 + v] = vol;
	if (rate) { p = 0xFFFFu / ((rate >> 4) + 1); if (p > 4095) p = 4095; if (p < 2) p = 2; fm_o[2 * v] = (u8)p; fm_o[2 * v + 1] = (u8)(p >> 8); }
	fm_o[7] = 0x38;
}
extern u8 ui_odd;
extern void ui_levels(void);        /* uifx.s: decaimento e niveis das 3 vozes (espectro e medidores) */

static void ui_frame(u8 rows)       /* niveis a cada quadro; rows linhas de tela redesenhadas por quadro */
{
	ui_odd = (u8)(++ui_tick & 1);
	ui_levels();
	while (rows) { scr_spec_row(ui_row); ui_row = (ui_row == 5) ? 0 : (u8)(ui_row + 1); rows--; }
}
/* ---------- a tela do PLAYER ---------- */
u8 pl_n = 1, pl_cur = 1;      /* posicao na lista: n/N */
u8 flg_shf, flg_rep;          /* SHF / REP */
static u16 g_rate;
static u8 tm, ts;                    /* duracao total */
static const char *cur_name = "";    /* nome (longo) da musica atual, usado quando o arquivo nao tem Title */

static void split_ms(u16 sec, u8 *m, u8 *s)   /* sec -> minutos e segundos por subtracao (sem divisao de 16 bits) */
{
	u8 mm = 0;
	while (sec >= 60) { sec -= 60; mm++; }
	*m = mm; *s = (u8)sec;
}

u8 put_u(char *d, u16 v)      /* decimal sem zeros a esquerda; devolve o numero de caracteres */
{
	char t[5]; u8 i = 0, n = 0;
	do { t[i++] = (char)('0' + v % 10); v /= 10; } while (v);
	while (i) d[n++] = t[--i];
	return n;
}

static void ui_flags(void)
{
	scr_flag(25, "SHF", flg_shf);                                       /* linha 23, a direita (Y145) */
	scr_flag(29, "REP", flg_rep);
}

static void ui_header(void)          /* "PLAYING n/N" */
{
	char s[16]; u8 i = 0;
	const char *t = "PLAYING ";
	while (*t) s[i++] = *t++;
	i += put_u(s + i, pl_cur); s[i++] = '/'; i += put_u(s + i, pl_n); s[i] = 0;
	scr_text(0, 20, s, 12, 0);
}

static void ui_song(void)            /* informacoes da musica: formato, clock, duracao, textos */
{
	scr_gl3(mix_on ? "IXO" : ymt_on ? "TOb" : "SGb");                                   /* glifos verdes das letras do YMT (Y243) */
	char s[16]; u8 i = 0;
	s[i++] = 'Y'; s[i++] = 'M'; s[i++] = (char)fmt_ch; if (ymt_on) s[i++] = (char)ymt_ver; s[i++] = ' ';
	i += put_u(s + i, song_rate); s[i++] = 'H'; s[i++] = 'z'; s[i] = 0;
	if (mix_on) { s[0] = 'M'; s[1] = 'I'; s[2] = 'X'; s[3] = '1'; s[4] = ' '; i = 5; i += put_u(s + i, mix_f0); s[i++] = 'H'; s[i++] = 'z'; s[i] = 0; }
	scr_text(1, 20, s, 12, 2);
	i = 0; s[i++] = 'P'; s[i++] = 'S'; s[i++] = 'G'; s[i++] = ' ';
	{ u16 k = (u16)(song_clock / 100000UL); i += put_u(s + i, k / 10); s[i++] = '.'; i += put_u(s + i, k % 10); }
	s[i++] = 'M'; s[i++] = 'H'; s[i++] = 'z'; s[i] = 0;
	if (ymt_on || mix_on) { const char *t = "OPL4"; i = 0; while (*t) s[i++] = *t++; s[i] = 0; }
	scr_text(2, 20, s, 12, 2);
	i = 0; s[i++] = 'L'; s[i++] = 'E'; s[i++] = 'N'; s[i++] = ' ';
	{ u8 m, sc; split_ms((u16)(nframes / song_rate), &m, &sc); scr_d2(s + i, m); i += 2; s[i++] = ':'; scr_d2(s + i, sc); i += 2; }
	s[i] = 0;
	scr_text(3, 20, s, 12, 2);
	scr_text(5, 0, ttl[0] ? ttl : cur_name, 32, 1);
	scr_text(6, 0, aut, 32, 0);
	scr_text(7, 0, cmt, 32, 0);
}

static void ui_static(void)
{
	u8 i;
	scr_clear();
	scr_text(0, 0, "YMSXTARI", 8, 1);
	scr_text(0, 9, "C41", 3, 0);                                       /* versao na tela (a ajuda /? traz tambem a data do build) */
	ui_header();
	scr_box();                                                            /* BOX de VOICES/LEVEL: linhas 8..15 (Ajustes #87/#91/#92) */
	scr_pal(1);                                                           /* texto branco do bloco 0 = ciano (autor e comentario, Ajuste #22) */
	scr_text(23, 0, "a eg kfc BACK", 32, 0);                          /* legenda (Y143): a = pausa (VCR; em pausa vira play), e/g = anterior/proximo, d k = F4 (scr.c) */
	for (i = 0; i < 24; i++) { sp_lvl[i] = 0; sp_pk[i] = 0; }
	for (i = 0; i < 3; i++) { me_lvl[i] = 0; me_pk[i] = 0; }
	ui_flags();
}

/* ---------- reproducao ---------- */
#define A_ENDED 0
#define A_NEXT  1
#define A_PREV  2
#define A_BACK  3

u8 kprev[5];

/* toca a musica ja aberta; loop_forever: volta ao quadro de laco ao fim; senao devolve A_ENDED. Devolve a acao pedida pelo teclado. */
static u8 play_loop(u8 loop_forever)
{
	u16 last, now, adv, sec;
	u8 k, act = A_ENDED, m, s;
	long f, sec_next;

	g_rate = song_rate; split_ms((u16)(nframes / g_rate), &tm, &ts);
	ui_song();
	scr_clock(0, 0); scr_progress(0);
	scr_text(22, 0, "", 32, 0);
	opl_fps = song_rate;
	if (want_all && !opl_ok) opl_ok = opl_detect();                 /* /O: o OPL4 e preciso mesmo sem digidrum */
	ay_on = (want_all && opl_ok && !ymt_on && !mix_on);
	if (want_all && !opl_ok) scr_text(22, 0, "No OPL4 found: playing on the PSG", 32, 1);
	if (ay_on) {
		if (!ay_loaded) { ay_load(); ay_loaded = 1; }
		ay_k = (((1789773UL >> 1) << 10) / 44100UL); ay_ek = (1789773UL * 16UL) / song_rate;     /* fm_o ja vem reescalado para o PSG do MSX (1789773 Hz) */
		silence(); ay_start(); ay_warm();                           /* PSG mudo; canais do AY no OPL4 em key-off; aquecimento do 1o key-on (Y239) */
	}
	if (ymt_on) { if (!ay_loaded) { ay_load(); ay_loaded = 1; } silence(); ay_warm(); PCMY_RESET(); }
	if (mix_on) { if (!ay_loaded) { ay_load(); ay_loaded = 1; } silence(); ay_warm(); }       /* YMT: aquecimento do 1o key-on e estado das vozes (Y242) */
	pollmode = (!noeffect && fxfmt < 2 && dd_any && !opl_ok);
	opl_use = (!noeffect && fxfmt < 2 && dd_any && opl_ok);
	dd_enable = pollmode | opl_use;
	if (!ymt_on && !mix_on) ratio_init(song_clock);          /* ratio_init escreve fm_tab em C000h (area FMT): la fica o overlay de PCM (Y246) */
	while (fm_keys()) ;
	for (k = 0; k < 5; k++) kprev[k] = 0xFF;
	if (pollmode) { fm_pollinit(); mp_noei = 1; }
	f = 0; adv = 0; sec_next = g_rate;
	if (mix_on) PCMM_BEGIN(0);
	if (!ymt_on && !mix_on) seek(0);
	play_frame(0);
	last = jif();
	for (;;) {
		if (pollmode) fm_vpoll();                 /* le/limpa o flag de quadro e conta o JIFFY; o fm_burst tambem conta o JIFFY quando o encontra */
		now = jif();
		if (now == last) { if (pollmode && dd_active) drum_burst(); continue; }
		adv += (u16)(now - last) * song_rate;
		last = now;
		if (adv >= song_vdp) {
			f += adv / song_vdp; adv %= song_vdp;
			if (f >= (long)nframes) {
				if (!(loop_forever && flg_rep)) { act = A_ENDED; break; }    /* faixa unica repete so com REP ligado (Ajuste #79) */
				while (f >= (long)nframes) f = f - (long)nframes + loopf;
				if (!ymt_on && !mix_on) seek(f);
				if (mix_on) PCMM_BEGIN((u32)f);
				sec_next = 0;                      /* depois do laco o decorrido recomeca no quadro de laco */
			}
			play_frame((u16)f);
			/* sem digidrum: niveis a cada quadro e 3 linhas redesenhadas; com digidrum (modo de varredura) cada uso da tela abre buraco na amostra
			   (medido: ~+4 ms por chamada), entao so a cada 4 quadros e com 2 linhas (AJUSTES Y40) */
			if (!pollmode) ui_frame(3);
			else if (!(++ui_div & 3)) ui_frame(2);
			if (f >= sec_next) {                   /* uma vez por segundo: relogio e barra de progresso */
				sec = (u16)f / g_rate; split_ms(sec, &m, &s); scr_clock(m, s);
				scr_progress((u8)(((u32)(u16)f << 8) / nframes)); sec_next = (long)(sec + 1) * g_rate;
			}
			kb_rd();
			for (k = 0; k < 5; k++) { u8 nw = kb_rows[k] & (u8)~kprev[k]; kprev[k] = kb_rows[k]; kb_rows[k] = nw; }
			if (kb_rows[3] & 0x04) { act = A_BACK; break; }       /* so ESC (Y249) */
			if ((kb_rows[4] & 0x80) || (kb_rows[0] & 0x08)) { act = A_NEXT; break; }       /* seta direita ou N */
			if ((kb_rows[4] & 0x10) || (kb_rows[0] & 0x20)) { act = A_PREV; break; }       /* seta esquerda ou P */
			if (kb_rows[1] & 0x01) { flg_shf ^= 1; ui_flags(); }  /* S */
			if (kb_rows[0] & 0x80) { flg_rep ^= 1; ui_flags(); }  /* R */
			if (kb_rows[4] & 0x01) {                              /* SPACE: pausa */
				silence();
				if (pollmode) { mp_noei = 0; fm_pollend(); }
				scr_text(22, 0, "PAUSED", 32, 1);
				scr_fill(23, 0, 1, 1);                                    /* em pausa o simbolo mostra a acao: play (Y143) */
				dd_active = 0;
				for (;;) {
					kb_rd();
					for (k = 0; k < 5; k++) { u8 nw = kb_rows[k] & (u8)~kprev[k]; kprev[k] = kb_rows[k]; kb_rows[k] = nw; }
					if (kb_rows[4] & 0x01) break;
					if (kb_rows[3] & 0x04) { act = A_BACK; break; }
					if ((kb_rows[4] & 0x80) || (kb_rows[0] & 0x08)) { act = A_NEXT; break; }
					if ((kb_rows[4] & 0x10) || (kb_rows[0] & 0x20)) { act = A_PREV; break; }
				}
				scr_fill(23, 0, 1, 0);                                    /* volta o simbolo de pausa */
				scr_text(22, 0, "", 32, 0);
				if (act != A_ENDED) break;
				if (pollmode) { fm_pollinit(); mp_noei = 1; }
				last = jif(); adv = 0; if (mix_on) PCMM_RESUME((u32)f);
			}
		}
	}
	if (pollmode) { while (fm_keys()) ; mp_noei = 0; fm_pollend(); }
	silence();
	return act;
}



/* ---------- lista de reproducao: itens de 44 B na mapper + tabela de diretorios (16 x 64 B) no fim do segmento (usados pelo BROWSE e pelo player) ---------- */
#define DIRTAB 12288
u8 pl_seg;
u8 dir_n;
u8 item[REC];                        /* [0] dirid [1..2] posicao no indice do diretorio [3..13] nome 8.3 [14..43] nome exibido */
char tmp64[64];

void it_rw(u8 i, u8 wr)
{
	u16 v = i;
	mp_seg = pl_seg; mp_off = (u16)((v << 5) + (v << 3) + (v << 2)); mp_n = REC;
	if (wr) { mp_src = (u16)item; mp_wrs(); } else { mp_dst = (u16)item; mp_rdd(); }
}

void dir_rw(u8 i, u8 wr)
{
	mp_seg = pl_seg; mp_off = (u16)(DIRTAB + ((u16)i << 6)); mp_n = 64;
	if (wr) { mp_src = (u16)tmp64; mp_wrs(); } else { mp_dst = (u16)tmp64; mp_rdd(); }
}

/* ---------- o codigo do BROWSE (overlay em C000h): guardado numa copia na mapper, recarregado depois que o lh5 usa a regiao ---------- */
extern u16 ovl_base, ovl_len;
extern void ovl_unpack(void);
extern u8 browse_run(u8 sd);
static u8 ovl_seg;
static void ovl_copy(u8 wr)          /* wr = 1: regiao -> mapper; 0: mapper -> regiao */
{
	u16 k = 0, n;
	while (k < ovl_len) {
		n = ovl_len - k; if (n > 256) n = 256;
		mp_seg = ovl_seg; mp_off = k; mp_n = n;
		if (wr) { mp_src = ovl_base + k; mp_wrs(); } else { mp_dst = ovl_base + k; mp_rdd(); }
		k += 256;
	}
}
/* ---------- tocar a lista ---------- */
static u16 rnd_s = 1;
static u8 rnd8(u8 n)                 /* 0..n-1 */
{
	rnd_s = (u16)(rnd_s * 25173u + 13849u + JIFFY);
	return (u8)((rnd_s >> 8) % n);
}

static void pl_draw_player(void)     /* rows 16..20: lista com o item atual em amarelo */
{
	u8 first, r, i, k, cur = (u8)(pl_cur - 1);
	char t[34];
	scr_fill(16, 0, 12, 0xF0); scr_fill(16, 20, 12, 0xF0);                /* Y158/Y159: linha inteira, F0h dos dois lados */
	scr_text(16, 12, "PLAYLIST", 8, 3);                                /* set 3 = mini-conjunto azul claro (so o player; nomes de pastas do BROWSE usam set 1) */
	first = (cur >= 1) ? (u8)(cur - 1) : 0;
	if ((u16)first + 4 > pl_n) first = (pl_n > 4) ? (u8)(pl_n - 4) : 0;
	for (r = 0; r < 4; r++) {
		i = (u8)(first + r);
		if (i >= pl_n) { scr_text((u8)(17 + r), 0, "", 32, 0); continue; }
		it_rw(i, 0);
		t[0] = (i == cur) ? (char)127 : ' '; t[1] = ' ';                  /* marcador = nota musical (Y142; so a linha atual, amarela) */
		for (k = 0; k < 30 && item[14 + k]; k++) t[2 + k] = (char)item[14 + k];
		t[2 + k] = 0;
		scr_text((u8)(17 + r), 0, t, 32, i == cur);
	}
}

static void fcb_set(const u8 *n11)
{
	u8 k;
	fcb[0] = 0;
	for (k = 0; k < 11; k++) fcb[1 + k] = n11[k];
	for (k = 12; k < 36; k++) fcb[k] = 0;
}

/* 1o argumento que NAO e chave (/x) da linha de comando, em 8.3 com brancos (so "[d:]nome.ext", sem pasta). O DOS so poe a 1a palavra na FCB1: com "YMSXTARI /O d001.ym" a FCB1 fica vazia (Y198). */
static u8 cl_name(u8 *n11, u8 *drv)
{
	u8 *cl = (u8 *)0x81, cln = *(u8 *)0x80, q = 0, ne = 0, ex = 0, inext = 0, c;
	for (;;) {
		while (q < cln && cl[q] == ' ') q++;
		if (q >= cln) return 0;
		if (cl[q] != '/') break;
		while (q < cln && cl[q] != ' ') q++;
	}
	for (c = 0; c < 11; c++) n11[c] = ' ';
	*drv = 0;
	if (q + 1 < cln && cl[q + 1] == ':') { *drv = (u8)((cl[q] & 0xDF) - 'A' + 1); q += 2; }
	while (q < cln && cl[q] != ' ' && cl[q] != '/') {
		c = cl[q++];
		if (c >= 'a' && c <= 'z') c -= 32;
		if (c == '\\') { for (c = 0; c < 11; c++) n11[c] = ' '; ne = ex = inext = 0; continue; }       /* pasta: fica so o ultimo componente, como a FCB do DOS faz (YMSXTARI /O pasta\arq.ym) */
		if (c == '.') { inext = 1; continue; }
		if (!inext) { if (ne < 8) n11[ne++] = c; }
		else if (ex < 3) n11[8 + ex++] = c;
	}
	return 1;
}
/* cn[31]: pagina 3 (macro no inicio do arquivo) */
void play_list(u8 start)      /* toca a lista a partir do item start; volta quando acaba (sem repetir), ou com F4/ESC */
{
	static u8 rep_set;
	u8 i = start, act, n, k, errs = 0;
	const char *e;
	if (!rep_set) { rep_set = 1; flg_rep = (pl_n == 1); }       /* lista de 1 faixa: REP comeca LIGADO (Ajuste #79) */
	for (;;) {
		it_rw(i, 0);
		dir_rw(item[0], 0);
		dos_fn = 0x5A; dos_de = (u16)tmp64; dos_a = 0; dos_b = 0; dos_call();           /* CHDIR para a pasta do item */
		fcb_set(item + 3);
		fcb[0] = (u8)((tmp64[1] == ':') ? (tmp64[0] & 0xDF) - 'A' + 1 : 0);      /* unidade do caminho "X:\DIR" (Ajuste #23) */
		for (k = 0; k < 30; k++) cn[k] = (char)item[14 + k];
		cn[30] = 0;
		cur_name = cn;
		pl_cur = (u8)(i + 1);
		ui_static(); pl_draw_player();
		e = eng_open();
		if (e) {
			scr_text(22, 0, e, 32, 1);
			act = A_ENDED;
			if (e[1] == 'b') act = A_BACK;                       /* "Aborted.": F4/ESC durante a descompactacao */
			else {                                                /* erro: 3 s na tela, F4/ESC interrompem; se TODAS as faixas seguidas falharam, volta ao BROWSE (Ajuste #25) */
				u16 t0 = jif();
				while ((u16)(jif() - t0) < 150) if (key_abort()) { act = A_BACK; break; }
				if (++errs >= pl_n) act = A_BACK;
			}
		} else {
			errs = 0;
			act = play_loop(pl_n == 1);
			eng_close();
		}
		if (act == A_BACK) { scr_pal(0); ovl_copy(0); return; }
		n = pl_n;
		if (act == A_PREV) { i = (i == 0) ? (u8)(n - 1) : (u8)(i - 1); continue; }
		if (flg_shf && n > 1) { k = i; while (k == i) k = rnd8(n); i = k; continue; }
		if ((u8)(i + 1) >= n) { if (flg_rep || act == A_NEXT) { i = 0; continue; } scr_pal(0); ovl_copy(0); return; }
		i++;
	}
}

/* Linha de comando (sem chave = musica no PSG e digidrum no OPL4 se houver, senao no PSG; /O = tudo pelo OPL4; /? = ajuda; valem em qualquer posicao) e o nome do arquivo quando a 1a palavra e uma chave (Y198).
   Devolve 1 se imprimiu a ajuda. Fica FORA de main(): os locais de main() ocupam a pilha durante toda a musica e no Expert 3 real a folga da pilha e de ~16 B; aqui eles somem quando a funcao volta (Y203). */
static u8 cmdline(void)
{
	u8 *cl = (u8 *)0x81, cln = *(u8 *)0x80, q, c;
	for (q = 0; q + 1 < cln; q++)
		if (cl[q] == '/') {
			c = cl[q + 1] | 0x20;
			if (c == 'o') { want_all = 1; want_opl = 1; }       /* /O: musica e digidrum so pelo OPL4, PSG mudo (Y213) */
			else if (cl[q + 1] == '?') {
				puts_("YMSXTARI C41 (MIX1/YMT overlays) built " __DATE__ " " __TIME__); crlf();
				puts_("Usage: YMSXTARI [file.ym] [/O|/?]"); crlf();
				puts_("  (none) music and digidrums on the PSG"); crlf();
				puts_("  /O     full playback on the OPL4: music and digidrums"); crlf();
				puts_("BROWSE F1 play F2 all F3 none ESC quit; player SPACE P/N S R ESC back"); crlf();
				return 1;
			}
		}
	if (fcb[1] == ' ') {                                  /* o DOS so poe a 1a palavra na FCB1: se ela e uma chave (/O d001.ym), o nome vem da linha de comando */
		u8 n11[11], dr;
		if (cl_name(n11, &dr) && n11[0] != ' ') { fcb_set(n11); fcb[0] = dr; }
	}
	return 0;
}
int main(void)
{
	u8 i;
	const char *e = 0;
#ifdef DIAG                                                    /* diagnostico (nunca numa candidata): mostra os valores que main() confere */
	{
		u16 v[4]; u8 q, w; static const char hx[] = "0123456789ABCDEF";
		v[0] = *(u16 *)6; v[1] = (u16)&e; v[2] = code_s; v[3] = (u16)(code_s + code_l);
		puts_("DIAG top(BDOS)=");
		for (q = 0; q < 4; q++) { for (w = 12; w < 16; w -= 4) { putch(hx[(v[q] >> w) & 15]); if (w == 0) break; } if (q == 0) puts_(" sp="); else if (q == 1) puts_(" code="); else if (q == 2) puts_(".."); }
		crlf();
		return 0;
	}
#endif
	if (*(u16 *)6 < 0xD600) { puts_("Memory layout unexpected."); crlf(); return 1; }      /* Y164: pagina 3 usada ate D4DFh (setor D1E0h..D3DFh, mp_buf D3E0h..D4DFh; FMT em C000h); o Expert 3 real tem topo D606h (sp D5F0h): folga de pilha ~270 B */
#ifdef LAYOUT_NEW
	if ((u16)&e < 0xC000 || (u16)(code_s + code_l) >= 0xBE00) { puts_("Memory layout unexpected."); crlf(); return 1; }       /* layout novo: o codigo pode ir ate BE00h (build.ps1 confere o resto) */
#else
	if ((u16)&e < 0xC000 || mp_imgend >= 0x7F00) { puts_("Memory layout unexpected."); crlf(); return 1; }
#endif
	if (cmdline()) return 0;                              /* /P /O /?: em funcao a parte, para os locais nao ficarem na pilha de main() durante a musica (Y203) */
	if (!mp_init()) { puts_("Needs MSX-DOS 2 with mapper."); crlf(); return 1; }
	pcm_seg = mp_alloc(); if (mp_err) { puts_("Not enough mapper memory."); crlf(); return 1; }
	mp_free_n--;
	pcm_stash();                                         /* as imagens dos overlays de PCM estao sobre C000h: para a mapper ANTES de ovl_unpack (Y246) */
	ovl_unpack();
	if (fcb[1] != ' ') {                                  /* com nome de arquivo: toca direto, sem o BROWSE */
		flg_rep = 1;                                      /* arquivo unico: REP comeca LIGADO (Ajuste #79) */
		scr_open(); ui_static();
		e = eng_open();
		if (e) { scr_text(22, 0, e, 32, 1); while (!key_hit()) ; }
		else { play_loop(1); eng_close(); }
		scr_close(); kbuf_flush();
		mp_free(pcm_seg); opl_off();
		return 0;
	}
	pl_seg = mp_alloc(); i = mp_err;
	ovl_seg = mp_alloc(); i |= mp_err;
	if (i) { puts_("Not enough mapper memory."); crlf(); return 1; }
	mp_free_n -= 2;
	pl_n = 0; dir_n = 0;
	ovl_copy(1);
	browse_run((u8)((fcb[0] && fcb[1] == ' ') ? fcb[0] - 1 : 0xFF));     /* "YMSXTARI C:": abre o BROWSE na unidade C: */
	kbuf_flush();
	mp_free(pl_seg); mp_free(ovl_seg); mp_free(pcm_seg);
	opl_off();
	return 0;
}
