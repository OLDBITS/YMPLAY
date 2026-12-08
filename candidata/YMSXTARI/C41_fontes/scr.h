/* scr.h - interface da tela do YMSXTARI (scr.c, scr.s) */
#ifndef SCR_H
#define SCR_H
#include "dosio.h"

extern u16 vw_addr, vw_src, vw_n;
extern u8 vw_val;
extern u8 kb_rows[5];
extern void vw_blk(void);
extern void vr_blk(void);
extern void vw_fill(void);
extern void bios_init32(void);
extern void bios_inittxt(void);
extern void kb_rd(void);
extern void kbuf_flush(void);
extern void vdp_wr(void);
extern void fntym_set(void);
extern void fnt5_set(void);
void scr_fill(unsigned char row, unsigned char col, unsigned char n, unsigned char v);
void scr_box(void);
void scr_pal(unsigned char player);
void scr_brw(void);
extern void pat_init(void);

void scr_open(void);
void scr_close(void);
void scr_clear(void);
void scr_text(u8 row, u8 col, const char *s, u8 w, u8 set);
void scr_d2(char *s, u8 v);
void scr_clock(u8 m, u8 s);
void scr_progress(u8 px);
void scr_spec_row(u8 r);
void scr_flag(u8 col, const char *label, u8 on);
extern u8 sp_lvl[24], sp_pk[24];
extern u8 sr_r, sr_buf[32];
extern void spec_fill(void);
extern u8 me_lvl[3], me_pk[3];

#endif
void scr_gl3(const char *n);   /* troca os glifos verdes S, G, b por 3 letras (YMT: "TOC"; "SGb" restaura) */
