
/* ====================== BROWSE: diretorio com nome longo (LFN), indice e lista de reproducao ======================
   O nome 8.3 e o que o programa usa por dentro (abrir, CHDIR); o nome longo so e EXIBIDO. Os nomes longos sao lidos direto dos setores do
   diretorio (_RDDRV 73h do Nextor, FAT16) porque a API do MSX-DOS so devolve o 8.3. Decisoes: AJUSTES.TXT Y37, Y38. */
extern u8 dos_fn, dos_a, dos_b;
extern u16 dos_de, dos_hl;
extern void dos_call(void);

#define SECBUF ((u8 *)0xD008)        /* setor (512 B) na pagina 3, logo acima das tabelas do lh5 (C000h..D007h) */
#define REC    44                    /* registro do indice: [0] flags (1 = pasta, 2 = marcado) [1..11] nome 8.3 [12..41] nome exibido [42..43] cluster */
#define MAXIDX 700
#define PLMAX  255
#define LROWS  19                    /* linhas da lista na tela (2..20) */

static u8 drv;                       /* unidade atual (0 = A:) */
static u32 fat_start, root_start, data_start;
static u16 root_secs;
static u8 spc;
static u8 idx_seg[2];
static u16 idx_n;
static u8 rec[REC];
static u16 cur_clu;                  /* cluster inicial do diretorio navegado (0 = raiz) */
static char cur_path[68];            /* "\DIR\SUB" */
static char orig_path[68];
static u8 lfn_exp, lfn_have, lfn_chk;
static char lfnb[40];
static u8 found; static u16 found_clu; static const u8 *find_name;
static const u8 lfo[13] = {1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30};

static u8 rdsec(u32 s)               /* le o setor s da unidade para SECBUF; 0 = ok */
{
	bdos(0x1A, (u16)SECBUF);
	dos_hl = (u16)(s >> 16); dos_de = (u16)s; dos_a = drv; dos_b = 1; dos_fn = 0x73;
	dos_call();
	return dos_a;
}

static u8 fat_init(void)             /* le o BPB; so FAT16 com setores de 512 B */
{
	u8 nf; u16 spf;
	if (rdsec(0)) return 0;
	if (SECBUF[11] != 0 || SECBUF[12] != 2) return 0;
	if (!(SECBUF[54] == 'F' && SECBUF[55] == 'A' && SECBUF[56] == 'T' && SECBUF[57] == '1' && SECBUF[58] == '6')) return 0;
	spc = SECBUF[13]; nf = SECBUF[16];
	fat_start = *(u16 *)(SECBUF + 14);
	root_secs = (u16)(*(u16 *)(SECBUF + 17) >> 4);
	spf = *(u16 *)(SECBUF + 22);
	root_start = fat_start + (u32)nf * spf;
	data_start = root_start + root_secs;
	return spc != 0 && spf != 0;
}

static u32 clu_sec(u16 c) { return data_start + (u32)(c - 2) * spc; }
static u16 fat_next(u16 c)
{
	if (rdsec(fat_start + (c >> 8))) return 0xFFFF;
	return ((u16 *)SECBUF)[c & 255];
}

static void rec_rw(u16 i, u8 wr)     /* registro i do indice (2 segmentos de 372 registros) */
{
	u8 s = 0;
	if (i >= 372) { s = 1; i -= 372; }
	mp_seg = idx_seg[s]; mp_off = (u16)((i << 5) + (i << 3) + (i << 2)); mp_n = REC;
	if (wr) { mp_src = (u16)rec; mp_wrs(); } else { mp_dst = (u16)rec; mp_rdd(); }
}

static u8 sfn_sum(const u8 *n)
{
	u8 s = 0, i;
	for (i = 0; i < 11; i++) s = (u8)(((s & 1) << 7) + (s >> 1) + n[i]);
	return s;
}

/* pass 0 = pastas (com ".."), 1 = arquivos .YM, 2 = procura a pasta de nome 8.3 find_name */
static void scan_entry(const u8 *e, u8 pass)
{
	u8 a = e[11], k, isdir;
	if (e[0] == 0xE5) { lfn_exp = 0; lfn_have = 0; return; }
	if (a == 0x0F) {                          /* entrada de nome longo (UTF-16, 13 caracteres, ordem inversa) */
		u8 seq = e[0], n;
		u16 base, ch;
		if (seq & 0x40) { lfn_exp = seq & 0x3F; lfn_chk = e[13]; lfn_have = 0; for (k = 0; k < 40; k++) lfnb[k] = 0; }
		else if (lfn_exp == 0 || (seq & 0x3F) != lfn_exp || e[13] != lfn_chk) { lfn_exp = 0; lfn_have = 0; return; }
		n = lfn_exp;
		base = (u16)(n - 1) * 13;
		for (k = 0; k < 13; k++) {
			ch = e[lfo[k]] | ((u16)e[lfo[k] + 1] << 8);
			if (base + k < 39) lfnb[base + k] = (ch == 0 || ch == 0xFFFF) ? 0 : ((ch >= 32 && ch < 127) ? (char)ch : '?');
		}
		lfn_exp--;
		if (lfn_exp == 0) lfn_have = 1;
		return;
	}
	isdir = (a & 0x10) != 0;
	if ((a & 0x0E) || (isdir && e[0] == '.' && e[1] == ' ')) { lfn_exp = 0; lfn_have = 0; return; }   /* rotulo, oculto, sistema, "." */
	if (pass == 2) {
		if (isdir) { for (k = 0; k < 11 && e[k] == find_name[k]; k++) ; if (k == 11) { found = 1; found_clu = e[26] | ((u16)e[27] << 8); } }
	} else if (pass == (u8)!isdir && (isdir || (e[8] == 'Y' && e[9] == 'M' && e[10] == ' '))) {
		rec[0] = isdir;
		for (k = 0; k < 11; k++) rec[1 + k] = e[k];
		if (lfn_have && lfn_chk == sfn_sum(e)) {
			for (k = 0; k < 29 && lfnb[k]; k++) rec[12 + k] = (u8)lfnb[k];
		} else {                                /* sem nome longo: NOME.EXT */
			u8 j = 0;
			for (k = 0; k < 8 && e[k] != ' '; k++) rec[12 + j++] = e[k];
			if (e[8] != ' ') { rec[12 + j++] = '.'; for (k = 8; k < 11 && e[k] != ' '; k++) rec[12 + j++] = e[k]; }
			k = j;
		}
		rec[12 + k] = 0;
		rec[42] = e[26]; rec[43] = e[27];
		rec_rw(idx_n++, 1);
	}
	lfn_exp = 0; lfn_have = 0;
}

static void scan_dir(u8 pass)
{
	u16 c = cur_clu, left;
	u32 sec;
	u8 i;
	lfn_exp = 0; lfn_have = 0;
	if (c == 0) { sec = root_start; left = root_secs; } else { sec = clu_sec(c); left = spc; }
	for (;;) {
		while (left) {
			if (rdsec(sec)) return;
			for (i = 0; i < 16; i++) {
				const u8 *e = SECBUF + ((u16)i << 5);
				if (e[0] == 0) return;
				scan_entry(e, pass);
				if (idx_n >= MAXIDX || found) return;
			}
			sec++; left--;
		}
		if (c == 0) return;
		c = fat_next(c);
		if (c < 2 || c >= 0xFFF0) return;
		sec = clu_sec(c); left = spc;
	}
}

static u8 getcd(char *dst)           /* caminho atual da unidade atual, com "\" na frente */
{
	dst[0] = '\\';
	dos_fn = 0x59; dos_b = (u8)(drv + 1); dos_de = (u16)(dst + 1); dos_a = 0;
	dos_call();
	return dos_a;
}

/* cluster do diretorio "\A\B" andando componente por componente pelos setores crus; 0xFFFF = nao achou */
static u16 path_clu(const char *p)
{
	u8 nm[11], k, c;
	u16 saved = cur_clu;
	u16 clu = 0;
	while (*p == '\\') p++;
	while (*p) {
		for (k = 0; k < 11; k++) nm[k] = ' ';
		k = 0;
		while (*p && *p != '\\' && *p != '.') { if (k < 8) nm[k++] = (u8)*p; p++; }
		if (*p == '.') { p++; k = 8; while (*p && *p != '\\') { if (k < 11) nm[k++] = (u8)*p; p++; } }
		for (k = 0; k < 11; k++) { c = nm[k]; if (c >= 'a' && c <= 'z') nm[k] = (u8)(c - 32); }
		while (*p == '\\') p++;
		cur_clu = clu; find_name = nm; found = 0;
		idx_n = 0; scan_dir(2);
		if (!found) { cur_clu = saved; return 0xFFFF; }
		clu = found_clu;
	}
	cur_clu = saved;
	return clu;
}

/* ---------- lista de reproducao: itens de 44 B na mapper + tabela de diretorios (16 x 64 B) no fim do segmento ---------- */
#define DIRTAB 12288
static u8 pl_seg;
static u8 dir_n;
static u8 item[REC];                 /* [0] dirid [1..2] posicao no indice do diretorio [3..13] nome 8.3 [14..43] nome exibido */
static char tmp64[64];

static void it_rw(u8 i, u8 wr)
{
	u16 v = i;
	mp_seg = pl_seg; mp_off = (u16)((v << 5) + (v << 3) + (v << 2)); mp_n = REC;
	if (wr) { mp_src = (u16)item; mp_wrs(); } else { mp_dst = (u16)item; mp_rdd(); }
}

static void dir_rw(u8 i, u8 wr)
{
	mp_seg = pl_seg; mp_off = (u16)(DIRTAB + ((u16)i << 6)); mp_n = 64;
	if (wr) { mp_src = (u16)tmp64; mp_wrs(); } else { mp_dst = (u16)tmp64; mp_rdd(); }
}

static u8 same_str(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }

static u8 dir_find(u8 add)           /* id do diretorio atual na tabela; 0xFF = nao esta (add = 1: acrescenta) */
{
	u8 i, k;
	for (i = 0; i < dir_n; i++) { dir_rw(i, 0); if (same_str(tmp64, cur_path)) return i; }
	if (!add) return 0xFF;
	if (dir_n >= 16) return 0xFE;
	for (k = 0; k < 63 && cur_path[k]; k++) tmp64[k] = cur_path[k];
	tmp64[k] = 0;
	dir_rw(dir_n, 1);
	return dir_n++;
}

static void pl_add(u16 pos)          /* acrescenta o registro rec (posicao pos) a lista; 1 = ok */
{
	u8 k, id = dir_find(1);
	if (pl_n >= PLMAX || id >= 16) return;
	item[0] = id; item[1] = (u8)pos; item[2] = (u8)(pos >> 8);
	for (k = 0; k < 11; k++) item[3 + k] = rec[1 + k];
	for (k = 0; k < 30; k++) item[14 + k] = rec[12 + k];
	it_rw(pl_n++, 1);
}

static void pl_del(u16 pos)          /* tira da lista o item do diretorio atual com essa posicao */
{
	u8 i, j, id = dir_find(0);
	if (id == 0xFF) return;
	for (i = 0; i < pl_n; i++) {
		it_rw(i, 0);
		if (item[0] == id && item[1] == (u8)pos && item[2] == (u8)(pos >> 8)) {
			for (j = i; j + 1 < pl_n; j++) { it_rw((u8)(j + 1), 0); it_rw(j, 1); }
			pl_n--;
			return;
		}
	}
}

static void sync_marks(void)         /* marca no indice os arquivos deste diretorio que ja estao na lista */
{
	u8 i, id = dir_find(0);
	u16 pos;
	if (id == 0xFF) return;
	for (i = 0; i < pl_n; i++) {
		it_rw(i, 0);
		if (item[0] != id) continue;
		pos = item[1] | ((u16)item[2] << 8);
		if (pos < idx_n) { rec_rw(pos, 0); rec[0] |= 2; rec_rw(pos, 1); }
	}
}

static void dir_load(void)
{
	idx_n = 0; found = 0;
	scan_dir(0); scan_dir(1);
	sync_marks();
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
	scr_text(16, 0, "PLAYLIST", 8, 1);
	first = (cur >= 1) ? (u8)(cur - 1) : 0;
	if ((u16)first + 4 > pl_n) first = (pl_n > 4) ? (u8)(pl_n - 4) : 0;
	for (r = 0; r < 4; r++) {
		i = (u8)(first + r);
		if (i >= pl_n) { scr_text((u8)(17 + r), 0, "", 32, 0); continue; }
		it_rw(i, 0);
		t[0] = (i == cur) ? '>' : ' '; t[1] = ' ';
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

static char *dos_name(const u8 *n11, char *d)   /* "NOME.EXT" para o CHDIR */
{
	u8 k, j = 0;
	for (k = 0; k < 8 && n11[k] != ' '; k++) d[j++] = (char)n11[k];
	if (n11[8] != ' ') { d[j++] = '.'; for (k = 8; k < 11 && n11[k] != ' '; k++) d[j++] = (char)n11[k]; }
	d[j] = 0;
	return d;
}

static void play_list(u8 start)      /* toca a lista a partir do item start; volta quando acaba (sem repetir), ou com F4/ESC */
{
	u8 i = start, act, n, k;
	const char *e;
	char nm[16];
	for (;;) {
		it_rw(i, 0);
		dir_rw(item[0], 0);
		dos_fn = 0x5A; dos_de = (u16)tmp64; dos_a = 0; dos_b = 0; dos_call();           /* CHDIR para a pasta do item */
		fcb_set(item + 3);
		for (k = 0; k < 30; k++) nm[k & 15] = 0;
		static char cn[31];
		for (k = 0; k < 30; k++) cn[k] = (char)item[14 + k];
		cn[30] = 0;
		cur_name = cn;
		pl_cur = (u8)(i + 1);
		ui_static(); pl_draw_player();
		e = eng_open();
		if (e) {
			scr_text(22, 0, e, 32, 1);
			{ u16 t0 = jif(); while ((u16)(jif() - t0) < 100) ; }
			act = A_ENDED;
		} else {
			act = play_loop(pl_n == 1);
			eng_close();
		}
		if (act == A_BACK) return;
		n = pl_n;
		if (act == A_PREV) { i = (i == 0) ? (u8)(n - 1) : (u8)(i - 1); continue; }
		if (flg_shf && n > 1) { k = i; while (k == i) k = rnd8(n); i = k; continue; }
		if ((u8)(i + 1) >= n) { if (flg_rep || act == A_NEXT) { i = 0; continue; } return; }
		i++;
		(void)nm;
	}
}

/* ---------- a tela do BROWSE ---------- */
static u16 b_top, b_cur;

static u8 mark_count(void) { return pl_n; }

static void br_line(u16 i, u8 row)
{
	char t[34]; u8 k;
	if (i >= idx_n) { scr_text(row, 0, "", 32, 0); return; }
	rec_rw(i, 0);
	t[0] = (i == b_cur) ? '>' : ' '; t[1] = (rec[0] & 2) ? '*' : ' ';
	for (k = 0; k < 30 && rec[12 + k]; k++) t[2 + k] = (char)rec[12 + k];
	t[2 + k] = 0;
	scr_text(row, 0, t, 32, rec[0] & 1);
}

static void br_status(void)
{
	char s[32]; u8 i = 0;
	const char *t = "FILES ";
	while (*t) s[i++] = *t++;
	i += put_u(s + i, idx_n);
	t = "  LIST "; while (*t) s[i++] = *t++;
	i += put_u(s + i, pl_n); s[i] = 0;
	scr_text(21, 0, s, 32, 0);
}

static void br_draw(void)
{
	u8 r;
	for (r = 0; r < LROWS; r++) br_line(b_top + r, (u8)(2 + r));
	br_status();
}

static void br_static(void)
{
	scr_clear();
	scr_text(0, 0, "YMSXTARI", 8, 1);
	scr_text(0, 20, "BROWSE", 6, 0);
	scr_text(1, 0, cur_path, 32, 1);
	scr_text(23, 0, "F1 PLAY F2 ALL F3 NONE F4 QUIT", 32, 0);
}

static void br_cursor(u16 nc)        /* move o cursor, ajusta a janela e redesenha so o que mudou */
{
	u16 old = b_cur, ot = b_top;
	b_cur = nc;
	if (b_cur < b_top) b_top = b_cur;
	if (b_cur >= b_top + LROWS) b_top = b_cur - LROWS + 1;
	if (b_top != ot) { br_draw(); return; }
	if (old >= b_top && old < b_top + LROWS) br_line(old, (u8)(2 + old - b_top));
	br_line(b_cur, (u8)(2 + b_cur - b_top));
}

static void enter_dir(void)          /* ENTER numa pasta: CHDIR, novo cluster, novo indice */
{
	char nm[16];
	u16 clu = rec[42] | ((u16)rec[43] << 8);
	dos_name(rec + 1, nm);
	dos_fn = 0x5A; dos_de = (u16)nm; dos_a = 0; dos_b = 0; dos_call();
	if (dos_a) { scr_text(22, 0, "Cannot enter folder.", 32, 1); return; }
	cur_clu = clu;
	getcd(cur_path);
	dir_load();
	b_top = 0; b_cur = 0;
	br_static(); br_draw();
}

static void go_parent(void)
{
	u16 i;
	for (i = 0; i < idx_n && i < 4; i++) { rec_rw(i, 0); if ((rec[0] & 1) && rec[1] == '.' && rec[2] == '.') { b_cur = i; enter_dir(); return; } }
}

static void browse(void)
{
	u8 k, rep = 0, last_k = 0, play = 0, did_play;
	u16 now, last;
	b_top = 0; b_cur = 0;
	dir_load();
	br_static(); br_draw();
	for (k = 0; k < 5; k++) kprev[k] = 0xFF;
	last = jif();
	for (;;) {
		now = jif();
		if (now == last) continue;
		last = now;
		kb_rd();
		{   /* arestas (tecla recem-pressionada) e repeticao das setas */
			u8 nw[5], r4 = kb_rows[4] & 0xF0;
			for (k = 0; k < 5; k++) { nw[k] = kb_rows[k] & (u8)~kprev[k]; kprev[k] = kb_rows[k]; }
			if (r4 && r4 == last_k) { if (++rep > 10 && !(rep & 1)) nw[4] |= r4; } else { rep = 0; last_k = r4; }
			for (k = 0; k < 5; k++) kb_rows[k] = nw[k];
		}
		if (kb_rows[3] & 0x01) return;                                           /* F4 = QUIT */
		if (kb_rows[4] & 0x20) { if (b_cur) br_cursor(b_cur - 1); }              /* seta acima */
		if (kb_rows[4] & 0x40) { if (b_cur + 1 < idx_n) br_cursor(b_cur + 1); }  /* seta abaixo */
		if (kb_rows[4] & 0x10) { br_cursor((b_cur > LROWS) ? (u16)(b_cur - LROWS) : 0); }                          /* seta esquerda = pagina acima */
		if (kb_rows[4] & 0x80) { br_cursor((b_cur + LROWS < idx_n) ? (u16)(b_cur + LROWS) : (u16)(idx_n ? idx_n - 1 : 0)); }   /* seta direita = pagina abaixo */
		if (kb_rows[3] & 0x20) go_parent();                                      /* BS = pasta acima */
		if (!idx_n) continue;
		if (kb_rows[4] & 0x01) {                                                 /* SPACE: marca/desmarca o arquivo */
			rec_rw(b_cur, 0);
			if (!(rec[0] & 1)) {
				if (rec[0] & 2) { rec[0] &= (u8)~2; rec_rw(b_cur, 1); pl_del(b_cur); }
				else if (pl_n < PLMAX) { rec[0] |= 2; rec_rw(b_cur, 1); pl_add(b_cur); }
				br_line(b_cur, (u8)(2 + b_cur - b_top)); br_status();
				if (b_cur + 1 < idx_n) br_cursor(b_cur + 1);
			}
		}
		if (kb_rows[2] & 0x40) {                                                 /* F2 = ALL: os arquivos da janela */
			u16 i;
			for (i = b_top; i < b_top + LROWS && i < idx_n; i++) {
				rec_rw(i, 0);
				if (!(rec[0] & 1) && !(rec[0] & 2) && pl_n < PLMAX) { rec[0] |= 2; rec_rw(i, 1); pl_add(i); }
			}
			br_draw();
		}
		if (kb_rows[2] & 0x80) {                                                 /* F3 = NONE: limpa a lista toda */
			pl_n = 0; dir_n = 0;
			{ u16 i; for (i = 0; i < idx_n; i++) { rec_rw(i, 0); if (rec[0] & 2) { rec[0] &= (u8)~2; rec_rw(i, 1); } } }
			br_draw();
		}
		play = 0;
		if (kb_rows[2] & 0x20) play = 1;                                         /* F1 */
		if (kb_rows[3] & 0x80) {                                                 /* ENTER */
			rec_rw(b_cur, 0);
			if (rec[0] & 1) { enter_dir(); continue; }
			play = 1;
		}
		if (play) {
			did_play = 0;
			if (!pl_n) {                                                         /* nada marcado: toca so o arquivo sob o cursor */
				rec_rw(b_cur, 0);
				if (!(rec[0] & 1)) { pl_add(b_cur); did_play = 1; }
			}
			if (pl_n) {
				flg_shf = flg_shf;
				play_list(0);
				getcd(cur_path);
				dos_fn = 0x5A; dos_de = (u16)cur_path; dos_a = 0; dos_b = 0; dos_call();
				if (did_play) pl_n = 0;
				br_static(); br_draw();
				for (k = 0; k < 5; k++) kprev[k] = 0xFF;
				last = jif();
			}
		}
	}
}

int main(void)
{
	u8 i;
	const char *e = 0;
	if (*(u16 *)6 < 0xD600) { puts_("TPA too small."); crlf(); return 1; }      /* tabelas do lh5 em C000h..D007h, setor em D008h..D207h + pilha */
	if ((u16)&e < 0xC000 || mp_imgend >= 0x7F00) { puts_("Memory layout unexpected."); crlf(); return 1; }
	if (!mp_init()) { puts_("Needs MSX-DOS 2 with mapper."); crlf(); return 1; }
	if (fcb[1] != ' ') {                                  /* com nome de arquivo: toca direto, sem o BROWSE */
		scr_open(); ui_static();
		e = eng_open();
		if (e) { scr_text(22, 0, e, 32, 1); bdos(8, 0); }
		else { play_loop(1); eng_close(); }
		scr_close();
		return 0;
	}
	idx_seg[0] = mp_alloc(); i = mp_err;
	idx_seg[1] = mp_alloc(); i |= mp_err;
	pl_seg = mp_alloc(); i |= mp_err;
	if (i) { puts_("Not enough mapper memory."); crlf(); return 1; }
	mp_free_n -= 3;
	drv = (u8)bdos(0x19, 0);
	getcd(orig_path);
	scr_open();
	if (!fat_init()) { scr_clear(); scr_text(10, 0, "FAT16 volume required.", 32, 1); bdos(8, 0); }
	else {
		getcd(cur_path);
		cur_clu = path_clu(cur_path);
		if (cur_clu == 0xFFFF) { scr_clear(); scr_text(10, 0, "Cannot read this folder.", 32, 1); bdos(8, 0); }
		else browse();
	}
	scr_close();
	dos_fn = 0x5A; dos_de = (u16)orig_path; dos_a = 0; dos_b = 0; dos_call();   /* volta a pasta de onde o programa foi chamado */
	mp_free(idx_seg[0]); mp_free(idx_seg[1]); mp_free(pl_seg);
	return 0;
}
