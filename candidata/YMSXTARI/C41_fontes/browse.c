/* browse.c - BROWSE do YMSXTARI: diretorio com nome longo (LFN), indice e marcacao da lista de reproducao.
   Este modulo e um OVERLAY: o codigo e ligado em C000h (area _OVL), guardado no fim do .COM e na mapper; as tabelas do lh5 usam a mesma
   regiao da pagina 3 durante a descompactacao, e o codigo e recarregado depois (ovl_load). Textos em ingles. Decisoes: AJUSTES.TXT Y37..Y40. */
#pragma codeseg OVL
#define DOSIO_NOPUTU
#include "scr.h"
#include "ym.h"
#define SECBUF ((u8 *)0xD1E0)        /* setor (512 B) logo apos o overlay na pagina 3 (Y164): overlay C000h..D1DFh no maximo (4576 B), setor D1E0h..D3DFh, mp_buf D3E0h */
#define MAXIDX 700
#define LROWS  19                    /* linhas da lista na tela (2..20) */

static u8 drv;                       /* unidade atual (0 = A:) */
static u16 fat_start, root_start, data_start;      /* FAT16: cabem em 16 bits (o setor de um cluster e que precisa de 32) */
static u16 root_secs;
static u8 spc;
static u8 idx_seg[2];
static u16 idx_n;
static u8 rec[REC];
static u16 cur_clu;                  /* cluster inicial do diretorio navegado (0 = raiz) */
static char cur_path[68];            /* "\DIR\SUB" */
static char orig_path[68];
static u8 lfn_ok, lfn_chk;
static u8 drive_view, orig_drv;       /* drive_view = 1: a tela mostra a lista de unidades (Ajuste #23) */
static char lfnb[40];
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
	root_start = fat_start + nf * spf;
	data_start = root_start + root_secs;
	return spc != 0 && spf != 0;
}

static u32 clu_sec(u16 c) { u32 t = (u16)(c - 2); t *= spc; return t + data_start; }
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

/* pass 0 = pastas (com ".."), 1 = arquivos .YM. O nome longo vem em entradas de atributo 0Fh (13 caracteres UTF-16 cada) antes da entrada 8.3,
   valido se o checksum guardado nelas bate com o do nome 8.3 */
static void scan_entry(const u8 *e, u8 pass)
{
	u8 a = e[11], k, isdir;
	u16 base, ch;
	if (e[0] == 0xE5) { lfn_ok = 0; return; }
	if (a == 0x0F) {
		if (e[0] & 0x40) { lfn_chk = e[13]; lfn_ok = 1; for (k = 0; k < 40; k++) lfnb[k] = 0; }
		else if (e[13] != lfn_chk) lfn_ok = 0;
		if (lfn_ok) {
			base = (u16)((e[0] & 0x3F) - 1) * 13;
			for (k = 0; k < 13; k++) {
				ch = e[lfo[k]] | ((u16)e[lfo[k] + 1] << 8);
				if (base + k < 39) lfnb[base + k] = (ch == 0 || ch == 0xFFFF) ? 0 : ((ch >= 32 && ch < 127) ? (char)ch : '?');
			}
		}
		return;
	}
	isdir = (a & 0x10) != 0;
	if (!(a & 0x0E) && pass == (u8)!isdir && (isdir ? !(e[0] == '.' && e[1] == ' ') : ((e[8] == 'Y' && e[9] == 'M') || (e[8] == 'M' && e[9] == 'I')))) {
		rec[0] = isdir;
		for (k = 0; k < 11; k++) rec[1 + k] = e[k];
		if (lfn_ok && lfn_chk == sfn_sum(e)) {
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
	lfn_ok = 0;
}
static void scan_dir(u8 pass)
{
	u16 c = cur_clu, left;
	u32 sec;
	u8 i;
	lfn_ok = 0;
	if (c == 0) { sec = root_start; left = root_secs; } else { sec = clu_sec(c); left = spc; }
	for (;;) {
		while (left) {
			if (rdsec(sec)) return;
			for (i = 0; i < 16; i++) {
				const u8 *e = SECBUF + ((u16)i << 5);
				if (e[0] == 0) return;
				scan_entry(e, pass);
				if (idx_n >= MAXIDX) return;
			}
			sec++; left--;
		}
		if (c == 0) return;
		c = fat_next(c);
		if (c < 2 || c >= 0xFFF0) return;
		sec = clu_sec(c); left = spc;
	}
}

static u8 getcd(char *dst)           /* caminho atual da unidade drv: "X:\DIR" (letra, ':' e '\' + o que o DOS devolve) */
{
	dst[0] = (char)('A' + drv); dst[1] = ':'; dst[2] = '\\';
	dos_fn = 0x59; dos_b = (u8)(drv + 1); dos_de = (u16)(dst + 3); dos_a = 0;
	dos_call();
	return dos_a;
}

/* cluster inicial do diretorio atual: _FFIRST (40h) em "." devolve a entrada do proprio diretorio (FIB: +19 = cluster inicial); na raiz nao ha "." (0 = raiz) */
static u16 init_clu(void)
{
	dos_fn = 0x40; dos_de = (u16)"."; dos_b = 0x16; dos_ix = (u16)SECBUF; dos_a = 0;
	dos_call();
	if (dos_a) return 0;
	return SECBUF[19] | ((u16)SECBUF[20] << 8);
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
	idx_n = 0;
	if (cur_clu == 0) {                      /* raiz: primeira entrada = lista de unidades */
		u8 k;
		for (k = 0; k < 11; k++) rec[1 + k] = ' ';
		for (k = 0; k < 8; k++) rec[1 + k] = rec[12 + k] = (u8)"<DRIVES>"[k];
		rec[0] = 9; rec[20] = 0; rec[42] = rec[43] = 0;
		rec_rw(idx_n++, 1);
	}
	scan_dir(0); scan_dir(1);
	sync_marks();
}

/* ---------- a tela do BROWSE ---------- */
static u16 b_top, b_cur;

static void br_line(u16 i, u8 row)
{
	char t[34]; u8 k;
	if (i >= idx_n) { scr_text(row, 0, "", 32, 0); return; }
	rec_rw(i, 0);
	t[0] = (rec[0] & 2) ? '+' : ' '; t[1] = (i == b_cur) ? '>' : ' ';      /* Y147: coluna 0 = marca de selecao '+', coluna 1 = cursor '>' */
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
	scr_brw();                                       /* "BROWSE" invertido (Y141) */
	scr_text(1, 0, drive_view ? "SELECT A DRIVE" : cur_path, 32, 1);
	scr_text(23, 0, "dh PLAY di ALL dj NONE kfc QUIT", 32, 0);        /* a..k = teclas invertidas (scr.c): F1 F2 F3 F4 */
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

static void dos_name(const u8 *n, char *d)      /* "NOME.EXT" para o CHDIR */
{
	u8 k;
	for (k = 0; k < 11; k++) if (n[k] != ' ') { if (k == 8) *d++ = '.'; *d++ = (char)n[k]; }
	*d = 0;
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
static void drives_show(void)        /* lista de unidades: _SELDSK (0Eh) devolve em A o numero de unidades (nao le os discos) */
{
	u8 d, n, k;
	dos_fn = 0x0E; dos_de = drv; dos_a = 0; dos_call(); n = dos_a;
	if (n < 1 || n > 8) n = 8;
	idx_n = 0;
	for (d = 0; d < n; d++) {
		rec[0] = 9;
		for (k = 0; k < 11; k++) rec[1 + k] = ' ';
		rec[1] = rec[12] = (u8)('A' + d); rec[13] = ':'; k = 14;
		if (d == drv) { rec[k++] = ' '; rec[k++] = '*'; }
		rec[k] = 0; rec[42] = d; rec[43] = 0;
		rec_rw(idx_n++, 1);
	}
	drive_view = 1; b_top = 0; b_cur = (drv < idx_n) ? drv : 0;
	br_static(); br_draw();
}

static void select_drive(u8 d)       /* ENTER numa unidade: ela vira a unidade ATUAL do DOS e o indice e relido */
{
	u8 old = drv;
	dos_fn = 0x0E; dos_de = d; dos_a = 0; dos_call();
	drv = d;
	if (!fat_init()) {
		drv = old; dos_fn = 0x0E; dos_de = old; dos_a = 0; dos_call();
		fat_init();
		scr_text(22, 0, "Drive not readable (FAT16 only).", 32, 1);
		return;
	}
	getcd(cur_path);
	cur_clu = init_clu();
	drive_view = 0;
	dir_load(); b_top = 0; b_cur = 0;
	br_static(); br_draw();
}

static void go_parent(void)
{
	u16 i;
	if (drive_view) { drive_view = 0; dir_load(); b_top = 0; b_cur = 0; br_static(); br_draw(); return; }   /* BS na lista de unidades = cancela */
	for (i = 0; i < idx_n && i < 4; i++) { rec_rw(i, 0); if ((rec[0] & 1) && rec[1] == '.' && rec[2] == '.') { b_cur = i; enter_dir(); return; } }
	drives_show();                                                         /* raiz: BS abre a lista de unidades */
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
		if (kb_rows[3] & 0x04) return;                                           /* ESC = QUIT (Y248) */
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
			if (rec[0] & 8) { if (drive_view) select_drive(rec[42]); else drives_show(); continue; }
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

/* ponto de entrada: o BROWSE inteiro; 0 = ok */
u8 browse_run(u8 sd)                 /* sd = unidade pedida na linha de comando (0 a 7) ou 0xFF */
{
	u8 i;
	idx_seg[0] = mp_alloc(); i = mp_err;
	idx_seg[1] = mp_alloc(); i |= mp_err;
	if (i) { scr_open(); scr_clear(); scr_text(10, 0, "Not enough mapper memory.", 32, 1); bdos(8, 0); scr_close(); return 1; }
	mp_free_n -= 2;
	drv = (u8)bdos(0x19, 0); orig_drv = drv;
	getcd(orig_path);
	scr_open();
	if (sd != 0xFF && sd != drv) { dos_fn = 0x0E; dos_de = sd; dos_a = 0; dos_call(); drv = sd; }      /* "YMSXTARI C:" */
	if (!fat_init()) { scr_clear(); scr_text(10, 0, "FAT16 volume required.", 32, 1); bdos(8, 0); }
	else {
		getcd(cur_path);
		cur_clu = init_clu();
		browse();
	}
	scr_close();
	drv = orig_drv; dos_fn = 0x0E; dos_de = orig_drv; dos_a = 0; dos_call();      /* volta a unidade e a pasta de onde o programa foi chamado */
	dos_fn = 0x5A; dos_de = (u16)orig_path; dos_a = 0; dos_b = 0; dos_call();
	mp_free(idx_seg[0]); mp_free(idx_seg[1]);
	mp_free_n += 2;
	return 0;
}
