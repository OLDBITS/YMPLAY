
/* ====================== V4 (YMSXTARI): MOTOR + telas ====================== */

/* ---------- texto da musica (copiado do cabecalho YM5/YM6) ---------- */
static char ttl[32], aut[32], cmt[32];
static u8 fmt_ch;                    /* '3', 'b', '5' ou '6' */
static u16 song_rate;                /* quadros por segundo do arquivo */
static u32 song_clock;               /* clock do PSG do arquivo */
static u8 song_vdp;                  /* 50 ou 60 (taxa real do video) */

static u32 skipcp(u32 p, u32 lim, char *d)
{
	u8 c, n = 0;
	while (p < lim && (c = getb(p++)) != 0)
		if (n < 31) d[n++] = (char)((c >= 32 && c < 127) ? c : '?');
	d[n] = 0;
	return p;
}

/* ---------- LHA: entrada pelo FCB, saida nos segmentos; progresso na linha 22 da tela ---------- */
static u8 inbuf[128];
static u16 inpos;
static u32 inrem, outpos;
static u32 dc_next, dc_step;       /* limite (em bytes) do proximo percentual e passo (total / 100) */
static u8 dc_rem, dc_acc, dc_pct;  /* resto (total % 100) e acumulador: o limite avanca sem multiplicar nem dividir */
static u16 dc_t;                   /* JIFFY da ultima atualizacao */
static u8 over;                    /* bytes pedidos alem do fim do fluxo: validos ate 2, truncados muito mais (AJUSTES Y13) */
static char ob[34];

static void st_pct(const char *label, u8 pct)     /* "<label>XXX%" na linha 22, XX alinhado a direita em 3 colunas */
{
	u8 i = 0, t = 0;
	while (*label) ob[i++] = *label++;
	if (pct >= 100) { ob[i++] = '1'; ob[i++] = '0'; ob[i++] = '0'; }
	else {
		while (pct >= 10) { pct -= 10; t++; }
		ob[i++] = ' '; ob[i++] = (char)(t ? '0' + t : ' '); ob[i++] = (char)('0' + pct);
	}
	ob[i++] = '%'; ob[i] = 0;
	scr_text(22, 0, ob, 32, 1);
}

u8 lh5_in(void)
{
	if (inrem == 0) { if (over < 255) over++; return 0; }
	if (inpos == 128) { bdos(0x14, 0x5C); inpos = 0; }
	inrem--;
	return inbuf[inpos++];
}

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
static void eng_close(void)
{
	u8 i;
	for (i = 0; i < nsegs; i++) mp_free(segtab[i]);
	nsegs = 0; dd_any = 0; dd_active = 0; fxfmt = 2; np = 14; fm_np = 14; ndrums = 0; cblk = 0xFFFF; pollmode = 0; dd_enable = 0;
}

static const char *eng_open2(void)
{
	u8 i, islha, lr;
	u32 fsize, p, attr, loopf32, nf, total, orig = 0, packed = 0, hs = 0, nl = 0;
	u16 nd, skip, chunks, c;

	nsegs = 0; dd_any = 0; dd_active = 0; fxfmt = 2; np = 14; fm_np = 14; ndrums = 0; cblk = 0xFFFF; pollmode = 0; dd_enable = 0;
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
		if (lr || outpos != orig) return "Invalid compressed stream.";
		if (over > 3) return "Truncated archive.";
	} else {
		/* carga: 2 registros de 128 B -> mp_buf -> segmento (relê desde o inicio) */
		fcb[0x20] = 0;
		chunks = (u16)((fsize + 255UL) >> 8);
		st_pct("Loading ... ", 0);
		for (c = 0; c < chunks; c++) {
			bdos(0x1A, (u16)mp_buf); bdos(0x14, 0x5C);
			bdos(0x1A, (u16)(mp_buf + 128)); bdos(0x14, 0x5C);
			mp_seg = segtab[c >> 6]; mp_off = (u16)(c & 63) << 8; mp_n = 256;
			mp_wr();
			if ((c & 63) == 63) st_pct("Loading ... ", (u8)((u32)c * 100UL / chunks));
		}
		bdos(0x10, 0x5C);
	}
	bdos(0x1A, 0x80);
	cblk = 0xFFFF;
	fsize = total;

	if (getb(0) == 'Y' && getb(1) == 'M' && getb(2) == '3' && (getb(3) == '!' || getb(3) == 'b')) {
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
		if (!(getb(0) == 'Y' && getb(1) == 'M' && getb(3) == '!' && (getb(2) == '5' || getb(2) == '6'))) return "Unsupported format (YM3/5/6 only).";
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
	ratio_init(song_clock);
	return 0;
}

static const char *eng_open(void)
{
	const char *e = eng_open2();
	if (e) eng_close();
	return e;
}

/* ---------- o 'espectro' das 3 vozes e os medidores (atualizados a cada quadro, algumas linhas por vez) ---------- */
static u8 ui_tick, ui_row;

static u8 pcol(u16 p)                /* coluna 0 (grave) .. 23 (agudo): 2 colunas por oitava, de 1,8 kHz a 27 Hz e abaixo */
{
	u8 e = 0, idx;
	if (p < 2) return 23;
	while (p >> (e + 1)) e++;        /* e = posicao do bit mais alto */
	idx = (u8)(e << 1);
	if (e && ((p >> (e - 1)) & 1)) idx++;
	return (u8)(23 - idx);
}

static void ui_frame(u8 rows)
{
	u8 v, c, vol, mix = fm_o[7];
	u16 pe;
	ui_tick++;
	for (c = 0; c < 24; c++) {
		if (sp_lvl[c]) sp_lvl[c] = (sp_lvl[c] > 3) ? (u8)(sp_lvl[c] - 3) : 0;
		if (sp_pk[c] > sp_lvl[c] && (ui_tick & 1)) sp_pk[c]--;
	}
	for (v = 0; v < 3; v++) {
		u8 lv;
		if (me_lvl[v]) me_lvl[v] = (me_lvl[v] > 3) ? (u8)(me_lvl[v] - 3) : 0;
		if (me_pk[v] > me_lvl[v] && (ui_tick & 1)) me_pk[v]--;
		vol = fm_o[8 + v];
		vol = (vol & 16) ? 12 : (u8)(vol & 15);
		lv = (u8)((vol << 1) + vol);
		if (lv > me_lvl[v]) me_lvl[v] = lv;
		if (me_lvl[v] > me_pk[v]) me_pk[v] = me_lvl[v];
		if (!lv) continue;
		if (!(mix & (1 << v))) {                          /* tom ligado: coluna pela altura da nota */
			pe = ((u16)(fm_o[2 * v + 1] & 15) << 8) | fm_o[2 * v];
			c = pcol(pe);
		} else if (!(mix & (8 << v))) c = 23;             /* so ruido: ponta aguda */
		else continue;
		if (lv > sp_lvl[c]) sp_lvl[c] = lv;
		if (sp_lvl[c] > sp_pk[c]) sp_pk[c] = sp_lvl[c];
	}
	while (rows--) { scr_spec_row(ui_row); ui_row = (ui_row == 5) ? 0 : (u8)(ui_row + 1); }
}

/* ---------- a tela do PLAYER ---------- */
static u8 pl_n = 1, pl_cur = 1;      /* posicao na lista: n/N */
static u8 flg_shf, flg_rep;          /* SHF / REP */
static u16 g_rate;
static u8 tm, ts;                    /* duracao total */
static const char *cur_name = "";    /* nome (longo) da musica atual, usado quando o arquivo nao tem Title */

static void split_ms(u16 sec, u8 *m, u8 *s)   /* sec -> minutos e segundos por subtracao (sem divisao de 16 bits) */
{
	u8 mm = 0;
	while (sec >= 60) { sec -= 60; mm++; }
	*m = mm; *s = (u8)sec;
}

static u8 put_u(char *d, u16 v)      /* decimal sem zeros a esquerda; devolve o numero de caracteres */
{
	char t[5]; u8 i = 0, n = 0;
	do { t[i++] = (char)('0' + v % 10); v /= 10; } while (v);
	while (i) d[n++] = t[--i];
	return n;
}

static void ui_flags(void)
{
	scr_text(21, 0, "SHF", 3, flg_shf);
	scr_text(21, 4, "REP", 3, flg_rep);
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
	char s[16]; u8 i = 0;
	s[i++] = 'Y'; s[i++] = 'M'; s[i++] = (char)fmt_ch; s[i++] = ' ';
	i += put_u(s + i, song_rate); s[i++] = 'H'; s[i++] = 'z'; s[i] = 0;
	scr_text(1, 18, s, 14, 0);
	i = 0; s[i++] = 'P'; s[i++] = 'S'; s[i++] = 'G'; s[i++] = ' ';
	{ u16 k = (u16)(song_clock / 100000UL); i += put_u(s + i, k / 10); s[i++] = '.'; i += put_u(s + i, k % 10); }
	s[i++] = 'M'; s[i++] = 'H'; s[i++] = 'z'; s[i] = 0;
	scr_text(2, 18, s, 14, 0);
	i = 0; s[i++] = 'L'; s[i++] = 'E'; s[i++] = 'N'; s[i++] = ' ';
	{ u8 m, sc; split_ms((u16)(nframes / song_rate), &m, &sc); scr_d2(s + i, m); i += 2; s[i++] = ':'; scr_d2(s + i, sc); i += 2; }
	s[i] = 0;
	scr_text(3, 18, s, 14, 0);
	scr_text(5, 0, ttl[0] ? ttl : cur_name, 32, 1);
	scr_text(6, 0, aut, 32, 0);
	scr_text(7, 0, cmt, 32, 0);
}

static void ui_static(void)
{
	u8 i;
	scr_clear();
	scr_text(0, 0, "YMSXTARI", 8, 1);
	ui_header();
	scr_text(8, 0, "VOICES", 6, 0); scr_text(8, 25, "LEVEL", 5, 0);
	scr_text(15, 0, "LOW", 3, 0); scr_text(15, 20, "HIGH", 4, 0); scr_text(15, 25, "A B C", 5, 0);
	scr_text(23, 0, "SPC PAUSE <- -> TRACK F4 BACK", 32, 0);
	for (i = 0; i < 24; i++) { sp_lvl[i] = 0; sp_pk[i] = 0; }
	for (i = 0; i < 3; i++) { me_lvl[i] = 0; me_pk[i] = 0; }
	ui_flags();
}

/* ---------- reproducao ---------- */
#define A_ENDED 0
#define A_NEXT  1
#define A_PREV  2
#define A_BACK  3

static u8 kprev[5];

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
	pollmode = (!noeffect && fxfmt < 2 && dd_any);
	dd_enable = pollmode;
	ratio_init(song_clock);
	while (fm_keys()) ;
	for (k = 0; k < 5; k++) kprev[k] = 0xFF;
	if (pollmode) { fm_pollinit(); mp_noei = 1; }
	f = 0; adv = 0; sec_next = g_rate;
	seek(0);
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
				if (!loop_forever) { act = A_ENDED; break; }
				while (f >= (long)nframes) f = f - (long)nframes + loopf;
				seek(f);
				sec_next = 0;                      /* depois do laco o decorrido recomeca no quadro de laco */
			}
			play_frame((u16)f);
			ui_frame(pollmode ? 1 : 2);
			if (f >= sec_next) {                   /* uma vez por segundo: relogio e barra de progresso */
				sec = (u16)f / g_rate; split_ms(sec, &m, &s); scr_clock(m, s);
				scr_progress((u8)(((u32)(u16)f << 8) / nframes)); sec_next = (long)(sec + 1) * g_rate;
			}
			kb_rd();
			for (k = 0; k < 5; k++) { u8 nw = kb_rows[k] & (u8)~kprev[k]; kprev[k] = kb_rows[k]; kb_rows[k] = nw; }
			if (kb_rows[3] & 0x05) { act = A_BACK; break; }       /* F4 ou ESC */
			if (kb_rows[4] & 0x80) { act = A_NEXT; break; }       /* seta direita */
			if (kb_rows[4] & 0x10) { act = A_PREV; break; }       /* seta esquerda */
			if (kb_rows[1] & 0x01) { flg_shf ^= 1; ui_flags(); }  /* S */
			if (kb_rows[0] & 0x80) { flg_rep ^= 1; ui_flags(); }  /* R */
			if (kb_rows[4] & 0x01) {                              /* SPACE: pausa */
				silence();
				if (pollmode) { mp_noei = 0; fm_pollend(); }
				scr_text(22, 0, "PAUSED", 32, 1);
				dd_active = 0;
				for (;;) {
					kb_rd();
					for (k = 0; k < 5; k++) { u8 nw = kb_rows[k] & (u8)~kprev[k]; kprev[k] = kb_rows[k]; kb_rows[k] = nw; }
					if (kb_rows[4] & 0x01) break;
					if (kb_rows[3] & 0x05) { act = A_BACK; break; }
					if (kb_rows[4] & 0x80) { act = A_NEXT; break; }
					if (kb_rows[4] & 0x10) { act = A_PREV; break; }
				}
				scr_text(22, 0, "", 32, 0);
				if (act != A_ENDED) break;
				if (pollmode) { fm_pollinit(); mp_noei = 1; }
				last = jif(); adv = 0;
			}
		}
	}
	if (pollmode) { while (fm_keys()) ; mp_noei = 0; fm_pollend(); }
	silence();
	return act;
}

int main(void)
{
	const char *e;
	if (fcb[1] == ' ') { puts_("Usage: YMSXTARI file.ym"); crlf(); return 1; }
	if ((u16)&e < 0xC000 || mp_imgend >= 0x7F00) { puts_("Memory layout unexpected."); crlf(); return 1; }
	if (!mp_init()) { puts_("Needs MSX-DOS 2 with mapper."); crlf(); return 1; }
	scr_open();
	ui_static();
	e = eng_open();
	if (e) { scr_text(22, 0, e, 32, 1); bdos(8, 0); }
	else { play_loop(1); eng_close(); }
	scr_close();
	return 0;
}
