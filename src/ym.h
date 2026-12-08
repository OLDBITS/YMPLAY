/* ym.h - declaracoes compartilhadas entre o codigo residente (ymsxtari.c) e o overlay do BROWSE (browse.c). */
#ifndef YM_H
#define YM_H
#include "dosio.h"

#define REC    44            /* registro do indice / item da lista: tamanho em bytes */
#define PLMAX  255

/* mapper (mapper.s) */
extern u8 mp_alloc(void);
extern void mp_free(u8 seg);
extern void mp_rdd(void);
extern void mp_wrs(void);
extern volatile u16 mp_src;
extern volatile u8 mp_free_n, mp_err, mp_seg;
extern volatile u16 mp_off, mp_n, mp_dst;

/* chamada generica do BDOS (dos.s) */
extern u8 dos_fn, dos_a, dos_b;
extern u16 dos_de, dos_hl, dos_ix;
extern void dos_call(void);

/* residente */
extern u16 jif(void);
extern u8 put_u(char *d, u16 v);
extern u8 kprev[5];
extern u8 pl_n, pl_cur, flg_shf, flg_rep;
extern u8 pl_seg, dir_n;
extern u8 item[REC];
extern char tmp64[64];
extern void it_rw(u8 i, u8 wr);
extern void dir_rw(u8 i, u8 wr);
extern void play_list(u8 start);

#endif
