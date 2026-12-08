/* scr.c - tela SCREEN 1 (32x24) do YMSXTARI: texto em 2 cores, relogio grande, progresso, 'espectro' de 3 vozes e medidores.
   Mapa de codigos de caractere (a cor de SCREEN 1 e por GRUPO de 8 codigos):
     0..7 barra verde 1..8 px | 8..15 amarela | 16..23 vermelha | 24..31 marca de pico (linha de 1 px na altura y)
     32..127 texto branco (ASCII) | 128..223 texto amarelo (ASCII + 96)
     224..238 tiles do relogio (vermelho) + 239 dois pontos | 240..247 progresso preenchido 1..8 px (ciano) | 248 trilha vazia (cinza)
   Textos da tela em ingles. Decisoes: AJUSTES.TXT Y36..Y39. */
#include "dosio.h"
#include "scr.h"
#include "bigdig.h"

extern u8 mp_buf[256];

#define NAME0 0x1800
#define COLT  0x2000

static u8 lb[32];                    /* linha de tela em montagem */
static const char flg_ch[6] = {'S', 'H', 'F', 'R', 'E', 'P'};   /* letras com glifo invertido: codigo 16 + indice (desligado: preto sobre branco, Y144) */
static const u8 onc[6] = {11, 12, 13, 14, 15, 29};              /* ligado: glifo normal em codigos livres do bloco 2, branco sobre vermelho (Y144) */
/* mini-conjuntos de glifos COLORIDOS (Ajustes #22/#80): copias de letras ASCII em codigos livres de cada bloco, para a cor valer so naquela linha.
   linhas 0..3 (bloco 0, verde): codigo = indice em TG0 (0..26); linha 8 (bloco 1, magenta): 224 + indice em TMG; linha 22 (bloco 2, verde): indice < 16 -> 224 + i, senao 8 + i */
static char tg0[] = "YMHzPSGLEN.:0123456789b";   /* 23 glifos: YM5 50Hz / PSG 2.0MHz / LEN 01:39 (codigos 0..22); o titulo YMSXTARI usa os codigos 24..31 */
static const char tmg[] = "VOICESL";
static const char tpl[] = "PLAYIST";                    /* linha 16: PLAYLIST em azul claro, codigos 241..247 do bloco 2 (Ajuste #107) */
static const char tg2[] = "Decrunhig.%0123456789";
static const char *mtab(u8 row) { return (row == 22) ? tg2 : (row == 8) ? tmg : (row == 16) ? tpl : tg0; }
static u8 mcode(u8 row, u8 c)
{
	const char *t = mtab(row);
	u8 i = 0;
	while (t[i] && t[i] != (char)c) i++;
	if (!t[i]) return c;                                    /* fora do conjunto: glifo normal */
	if (row == 22) return (i < 16) ? (u8)(224 + i) : (u8)(8 + i);
	return (row == 16) ? (u8)(241 + i) : (row == 8) ? (u8)(224 + i) : i;
}
static void vput(u16 addr, const u8 *src, u16 n);
static void vrd(u16 addr, u8 *dst, u16 n) { vw_addr = addr; vw_src = (u16)dst; vw_n = n; vr_blk(); }   /* le n bytes da VRAM */
static void fil(u16 addr, u16 n, u8 v) { vw_addr = addr; vw_n = n; vw_val = v; vw_fill(); }   /* preenche n bytes da VRAM com v (menos codigo que repetir as 4 atribuicoes) */
static void mg(u16 blk, u8 row)                            /* copia os glifos do conjunto da linha row, do ASCII do bloco blk, para os codigos novos */
{
	const char *t = mtab(row);
	u8 c;
	while ((c = (u8)*t++)) {
		vrd(blk + ((u16)c << 3), lb, 8);
		vput(blk + ((u16)mcode(row, c) << 3), lb, 8);
	}
}
/* Y243: troca os glifos verdes S, G e b (indices 5, 6 e 22 de tg0; so o PSG/YM3b os usam) por tres letras a escolha (YMT: "TOC" para "YMT2" e "OPL4 PCM"); "SGb" restaura. As letras fora de tg0 saem BRANCAS. */
void scr_gl3(const char *n)
{
	static const u8 ix[3] = {5, 6, 22};
	u8 k;
	for (k = 0; k < 3; k++) { tg0[ix[k]] = n[k]; vrd((u16)(u8)n[k] << 3, lb, 8); vput((u16)ix[k] << 3, lb, 8); }
}
static const char keych[13] = "SPCF<S>123E";   /* Y248: codigo 5 = S e codigo 10 = E (formam ESC com o C do codigo 2); o glifo "-" e o "4" nao eram mais usados */   /* caracteres das teclas da legenda: viram os codigos 0..10 do bloco 2 */
static u8 sv_clr[3];                 /* FORCLR, BAKCLR, BDRCLR do DOS (restaurados ao sair) */
__at (0xF3E9) u8 FORCLR;
__at (0xF3EA) u8 BAKCLR;
__at (0xF3EB) u8 BDRCLR;

static void vput(u16 addr, const u8 *src, u16 n) { vw_addr = addr; vw_src = (u16)src; vw_n = n; vw_blk(); }

/* cor (frente << 4 | fundo) de cada grupo de 8 codigos: fundo PRETO (1); grupo 2 (letras invertidas: o glifo complementado tem 1 no FUNDO da letra): frente BRANCA (15), fundo AZUL ESCURO (4) = letra azul escuro sobre caixa branca */
static const u8 coltab[32] = {
	0xC1, 0xA1, 0xF1, 0xF1, 0xF1, 0xF1, 0xF1, 0xF1, 0xF1, 0xF1, 0xF1, 0xF1, 0xF1, 0xF1, 0xF1, 0xF1,   /* 0..127: verde ESCURO (12), amarelo (10), invertido, branco (pico/texto) */
	0xA1, 0xA1, 0xA1, 0xA1, 0xA1, 0xA1, 0xA1, 0xA1, 0xA1, 0xA1, 0xA1, 0xA1,                            /* 128..223: texto amarelo (cor 10, Ajuste #22) */
	0x61, 0x61, 0x71, 0xE1                                                                             /* 224..255: relogio (vermelho ESCURO, 6), progresso (ciano), trilha/bolinhas (cinza) */
};

void scr_open(void)
{
	u8 i, k, b;
	u16 a;
	sv_clr[0] = FORCLR; sv_clr[1] = BAKCLR; sv_clr[2] = BDRCLR;
	FORCLR = 15; BAKCLR = 1; BDRCLR = 1;        /* fundo e borda PRETOS (Ajuste #11) */
	bios_init32();
	fnt5_set();                                       /* fonte 5x7 propria (FONT5X7.MAC) no lugar da fonte da ROM, ANTES de pat_init/copias (Ajuste #117) */
	lb[0] = 0xD0; vput(0x1B00, lb, 1);            /* esconde os sprites (fim da tabela de atributos) */
	pat_init();                                   /* barras, picos, progresso, trilha, bolinhas e letras invertidas (vdp.s) */
	/* texto amarelo = copia do texto branco (codigos 32..127 -> 128..223) */
	for (a = 0; a < 3; a++) {
		vrd(0x100 + a * 256, mp_buf, 256);
		vput(0x400 + a * 256, mp_buf, 256);
	}
	/* relogio: 15 tiles (o em branco = espaco) e os dois pontos */
	for (i = 0; i < 22; i++) vput((u16)bd_code[i] << 3, bd_pat[i], 8);       /* relogio V1 (Y129): 22 tiles; 224..239 vermelhos pelo grupo, 23 e 251..255 so por codigo (abaixo) */
	/* modo "1.5" (Ajuste #21/#82): GRAFICO 2 como tela de caracteres. Tres blocos de 256 padroes (linhas de tela 0-7, 8-15, 16-23), cor por LINHA de pixel.
	   Passo 1: os 3 blocos recebem a MESMA fonte e as MESMAS cores (a tela fica identica a da SCREEN 1; EXP01 mediu 0 pixels de diferenca). */
	for (b = 1; b < 3; b++)
		for (k = 0; k < 8; k++) {
			vrd((u16)k << 8, mp_buf, 256);
			vput(((u16)b << 11) + ((u16)k << 8), mp_buf, 256);
		}
	for (b = 0; b < 3; b++)
		for (k = 0; k < 32; k++) {
			fil(COLT + ((u16)b << 11) + ((u16)k << 6), 64, coltab[k]);
		}
	/* Ajuste #24: teclas da legenda (linha 23, bloco 2) = copia do glifo nos codigos 0..10 (as barras nao existem no bloco 2), cor azul escuro sobre branco */
	for (k = 0; k < 11; k++) {
		vrd(0x1000 + ((u16)keych[k] << 3), lb, 8);
		vput(0x1000 + ((u16)k << 3), lb, 8);
	}
	fil(COLT + 0x1000, 128, 0x4F);
	{	/* Y143: simbolos de VCR nos codigos das teclas (0 pausa, 1 play, 4 anterior, 6 proximo); Y142: nota musical (0Eh) no codigo 223 do bloco 2 (marcador da lista, amarelo); Y144: rotulos 'ligado' */
		static const u8 vcr[4][8] = {{0, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0}, {0x40, 0x60, 0x70, 0x78, 0x78, 0x70, 0x60, 0x40},
			{0xC2, 0xC6, 0xCE, 0xDE, 0xDE, 0xCE, 0xC6, 0xC2}, {0x43, 0x63, 0x73, 0x7B, 0x7B, 0x73, 0x63, 0x43}};
		static const u8 vcc[4] = {0, 1, 4, 6};
		static const u8 note[8] = {0x38, 0x3C, 0x24, 0x24, 0xE4, 0xDC, 0x18, 0};
		for (k = 0; k < 4; k++) vput(0x1000 + ((u16)vcc[k] << 3), vcr[k], 8);
		vput(0x1000 + (223 << 3), note, 8);
		for (k = 0; k < 6; k++) { vrd(0x1000 + ((u16)(u8)flg_ch[k] << 3), lb, 8); vput(0x1000 + ((u16)onc[k] << 3), lb, 8); }
	}
	fntym_set();                                                                 /* FONTYM.MAC: glifos do BOX (bloco 1, codigos 16..23) e F0h (bloco 2) */
	fil(COLT + 0x800 + 2 * 64, 64, 0x71);        /* bloco 1, grupo 2 (codigos 16..23): moldura em ciano */
	fil(COLT + 0x1000 + 30 * 64, 64, 0xF4);      /* bloco 2, grupo 30 (F0h e PLAYLIST, 240..247): branco sobre azul escuro, a linha inteira (Y158/Y159) */
	/* mini-conjuntos coloridos: glifos e cores (verde escuro 12 = 0xC1, magenta 13 = 0xD1) */
	mg(0, 1); mg(0x800, 8); mg(0x1000, 22); mg(0x1000, 16);
	{ const char *tt = "YMSXTARI"; u8 q; for (q = 0; q < 8; q++) { vrd((u16)(u8)tt[q] << 3, lb, 8); vput((u16)(24 + q) << 3, lb, 8); } }   /* glifos do titulo */
	fil(COLT, 192, 0xC1);                         /* bloco 0, grupos 0..3 (codigos 0..31): verde */
	fil(COLT + 0x800 + 28 * 64, 64, 0xD1);        /* bloco 1, grupo 28 (224..231): magenta */
	fil(COLT + 23 * 8, 8, 0x61);                  /* bloco 0, codigo 23: tile do relogio, vermelho escuro */
	fil(COLT + 251 * 8, 40, 0x61);                /* bloco 0, codigos 251..255: tiles do relogio */
	fil(COLT + 0x1000 + 3 * 64, 64, 0xC1);        /* bloco 2, grupo 3 (24..31): verde */
	fil(COLT + 0x1000 + 28 * 64, 128, 0xC1);      /* bloco 2, grupos 28..29 (224..239): verde */
	fil(COLT + 0x1000 + 11 * 8, 40, 0xF6);        /* bloco 2, codigos 11..15 e 29: rotulos SHF/REP ligados, branco sobre vermelho (Y144) */
	fil(COLT + 0x1000 + 29 * 8, 8, 0xF6);
	scr_pal(0);                                                                   /* comeca no BROWSE: branco e amarelo 11 (o player chama scr_pal(1) em ui_static) */
	vw_val = 0x02; vw_n = 0; vdp_wr();            /* R#0 = 02h: M3 (grafico 2) */
	vw_val = 0xFF; vw_n = 3; vdp_wr();            /* R#3 = FFh: tabela de cores em 2000h, SEM espelhamento (6 KB) */
	vw_val = 0x03; vw_n = 4; vdp_wr();            /* R#4 = 03h: tabela de padroes em 0000h, SEM espelhamento (6 KB) */
}
void scr_close(void)
{
	FORCLR = sv_clr[0]; BAKCLR = sv_clr[1]; BDRCLR = sv_clr[2];
	bios_inittxt();
}

void scr_clear(void)
{
	fil(NAME0, 768, 32);
}

/* texto em (row, col), largura w (completa com espacos, trunca); set 0 = branco, 1 = amarelo */
void scr_text(u8 row, u8 col, const char *s, u8 w, u8 set)
{
	u8 i = 0, c;
	while (i < w) {
		c = 32;
		if (*s) { c = (u8)*s++; if (c < 32 || c > 127) c = '?'; }   /* 127 = nota musical (marcador da lista; com set 1 vira 223, Y142) */
		if (row == 23 && c >= 'a' && c <= 'k') c -= 'a';            /* legenda (linha 23): a..k = glifos das teclas, invertidos, codigos 0..10 do bloco 2 = KEYCH (Ajuste #24) */
		else if (set >= 2) c = mcode(row, c);                        /* texto verde (linhas 1..3 e 22) */
		else if (set == 1 && row == 0 && col == 0 && i < 8) c = (u8)(24 + i);   /* titulo YMSXTARI: glifos proprios (amarelo vivo nas duas telas, Ajuste #97) */
		else if (set) c += 96;
		lb[i++] = c;
	}
	vput(NAME0 + ((u16)row << 5) + col, lb, w);
}

/* dois digitos decimais de v (0..99) em s[0..1] */
void scr_d2(char *s, u8 v)
{
	u8 t = '0';
	while (v >= 10) { v -= 10; t++; }
	s[0] = (char)t; s[1] = (char)('0' + v);
}

/* um digito grande (2x3 tiles, 16x24 px) com o canto superior esquerdo em (1, col) */
static void big_digit(u8 col, u8 d)
{
	u8 r, c, t;
	for (r = 0; r < 3; r++) {
		for (c = 0; c < 2; c++) {
			t = bd_map[d][r * 2 + c];
			lb[c] = (t == 255) ? 32 : bd_code[t];
		}
		vput(NAME0 + ((u16)(1 + r) << 5) + col, lb, 2);
	}
}

/* relogio MM:SS nas linhas 1..3, colunas 0..11 (digitos nas colunas 0, 3, 7 e 10; dois pontos na coluna 5) */
void scr_clock(u8 m, u8 s)
{
	u8 d;
	char t[2];
	scr_d2(t, m);
	d = (u8)(t[0] - '0'); big_digit(0, d);
	d = (u8)(t[1] - '0'); big_digit(3, d);
	lb[0] = 32; vput(NAME0 + (1 << 5) + 5, lb, 1);
	lb[0] = bd_code[20]; vput(NAME0 + (2 << 5) + 5, lb, 1);
	lb[0] = bd_code[21]; vput(NAME0 + (3 << 5) + 5, lb, 1);
	scr_d2(t, s);
	d = (u8)(t[0] - '0'); big_digit(6, d);                      /* Y137: dois pontos centralizados (1 coluna de folga de cada lado) */
	d = (u8)(t[1] - '0'); big_digit(9, d);
}

/* barra de progresso na linha 4: px = posicao 0..255 */
void scr_progress(u8 px)
{
	u8 c, cut = px >> 3, f = px & 7;
	for (c = 0; c < 32; c++) {
		if (c < cut) lb[c] = 247;
		else if (c == cut && f) lb[c] = (u8)(240 + f - 1);
		else lb[c] = 248;
	}
	vput(NAME0 + (4 << 5), lb, 32);
}

/* ---------- 'espectro' (24 colunas) e medidores (3 colunas): barras de 6 linhas de tela (48 px), linhas 9..14 ---------- */
/* os arrays sp_lvl/sp_pk/me_lvl/me_pk e o preenchimento da linha estao em vdp.s (spec_fill) */
void scr_spec_row(u8 r)
{
	sr_r = r;
	spec_fill();
	vput(NAME0 + ((u16)(9 + r) << 5) + 1, sr_buf, 30);      /* colunas 1..30: as bordas do BOX (colunas 0 e 31) sao desenhadas uma vez por scr_box (Ajuste #91) */
}

/* preenche n celulas da linha row, a partir da coluna col, com o codigo v */
void scr_fill(u8 row, u8 col, u8 n, u8 v)
{
	fil(NAME0 + ((u16)row << 5) + col, n, v);
}

/* BOX de VOICES/LEVEL (Ajustes #86/#87/#92): bordas e titulos, desenhados uma vez quando a tela de PLAY surge. Codigos 16..23 do bloco 1 = glifos da FONTYM.MAC:
   16 canto sup.esq., 17 sup.dir., 18 inf.esq., 19 inf.dir., 20 horizontal, 21 vertical, 22 tee que fecha o titulo pela esquerda, 23 pela direita */
/* cor do conjunto amarelo (codigos 128..223): player = amarelo vivo 10, BROWSE = amarelo claro 11 (Ajustes #22/#96). O branco e branco nas duas telas (Ajuste #104: sem ciano) */
void scr_pal(u8 player)
{
	u8 b;
	fil(COLT + 3 * 64, 64, 0x1A);                                                  /* bloco 0, grupo 3 (codigos 24..31): titulo YMSXTARI INVERTIDO (preto sobre amarelo 10) nas duas telas (Y141) */
	if (player) {                                                                  /* player: os codigos 224..229 sao tiles do relogio (vermelho) */
		for (b = 0; b < 6; b++) vput((u16)bd_code[b] << 3, bd_pat[b], 8);
		fil(COLT + 224 * 8, 48, 0x61);
	} else {                                                                       /* BROWSE: 224..229 = B R O W S E (preto sobre branco, Y141) */
		static const char brs[] = "BROWSE";
		for (b = 0; b < 6; b++) { vrd((u16)(u8)brs[b] << 3, lb, 8); vput((u16)(224 + b) << 3, lb, 8); }
		fil(COLT + 224 * 8, 48, 0x1F);
	}
	for (b = 0; b < 3; b++) fil(COLT + ((u16)b << 11) + 16 * 64, 768, player ? 0xA1 : 0xB1);   /* amarelo (codigos 128..223): 10 no player, 11 (claro) no BROWSE: pastas e caminho (Ajuste #22) */
}
static void lbs(u8 at, const char *s, u8 m) { while (*s) { lb[at++] = m ? mcode(8, (u8)*s) : (u8)*s; s++; } }
void scr_box(void)
{
	u8 i;
	for (i = 0; i < 32; i++) lb[i] = 20;
	lb[0] = 16; lb[31] = 17; lb[4] = 22; lb[11] = 23; lb[26] = 22; lb[30] = 23;
	lbs(5, "VOICES", 1); lbs(27, "LVL", 1);                       /* titulos em magenta (Ajuste #22); LVL sobre as barras A B C (Y134) */
	vput(NAME0 + (8 << 5), lb, 32);
	for (i = 0; i < 32; i++) lb[i] = 20;
	lb[0] = 18; lb[31] = 19; lb[1] = 22; lb[5] = 23; lb[20] = 22; lb[25] = 23;
	lbs(2, "LOW", 0); lbs(21, "HIGH", 0); lb[27] = 'A'; lb[28] = 'B'; lb[29] = 'C';       /* A B C juntos, uma coluna a esquerda da borda (Y133/Y140) */
	vput(NAME0 + (15 << 5), lb, 32);
	lb[0] = 21;
	for (i = 9; i < 15; i++) { vput(NAME0 + ((u16)i << 5), lb, 1); vput(NAME0 + ((u16)i << 5) + 31, lb, 1); }
}

/* titulo BROWSE invertido (Y141): codigos 224..229 na linha 0, coluna 20 (glifos e cor em scr_pal(0)) */
void scr_brw(void)
{
	u8 i;
	for (i = 0; i < 6; i++) lb[i] = (u8)(224 + i);
	vput(NAME0 + 20, lb, 6);
}

/* indicador de estado (linha 23, Y144/Y145): bolinha (cheia = ligado, vazia = desligado) na coluna col e o rotulo de 3 letras INVERTIDO em col+2..col+4 (so SHF e REP) */
void scr_flag(u8 col, const char *label, u8 on)
{
	u8 i, k;
	for (i = 0; i < 3; i++) {                                                       /* sem bolinha (Y144); linha 23 (Y145) */
		lb[i] = 32;
		for (k = 0; k < 6; k++) if (label[i] == flg_ch[k]) lb[i] = on ? onc[k] : (u8)(16 + k);
	}
	vput(NAME0 + (23 << 5) + col, lb, 3);
}