/* eng.h - buffers do motor e a interface entre o programa principal (ymsxtari.c) e os overlays de PCM (pcmy.c = YMT; pcmm.c = MIX1) (Y246).
   Os overlays sao ligados em C000h, cada um com uma tabela de saltos no inicio (ovy.s/ovm.s); o principal os chama por ponteiro de funcao. Tudo que os dois lados veem fica AQUI,
   para uma mudanca de um lado nao quebrar o outro sem aviso. */
#ifndef ENG_H
#define ENG_H
#include "ym.h"
#include "scr.h"

/* Buffers do MOTOR na pagina 3 (D008h..D3C9h), FORA da imagem (Ajuste #93). Acima das tabelas do lh5 (C000h..D007h). eng_open2 zera a faixa a cada faixa de musica. */
#define ENG_BASE   ((u8 *)0xD008)
#define ENG_LEN    962          /* D008h..D3C9h: ENG + ENG2 (espectro, D300h) + ENG3 (fastmath, D360h); zerada a cada musica */
#define cn         ((char *)(ENG_BASE + 722))       /* 31: nome exibido do item que esta tocando */
#define ttl        ((char *)(ENG_BASE + 626))       /* 32: titulo, autor e comentario da musica (so o player os usa) */
#define aut        ((char *)(ENG_BASE + 658))       /* 32 */
#define cmt        ((char *)(ENG_BASE + 690))       /* 32 */
#define segtab     (ENG_BASE)                       /* 255 */
#define inbuf      (ENG_BASE + 255)                 /* 128 */
#define cur_s      ((long *)(ENG_BASE + 384))       /* 16 x 4 = 64 */
#define plane_off  ((u32 *)(ENG_BASE + 448))        /* 16 x 4 = 64 */
#define dd_off     ((u16 *)(ENG_BASE + 512))        /* 16 x 2 = 32 */
#define dd_len     ((u16 *)(ENG_BASE + 544))        /* 16 x 2 = 32 */
#define cs8        (ENG_BASE + 576)                 /* 16 */
#define ob         ((char *)(ENG_BASE + 592))       /* 34 */

#define OPL_HDR   0x200000UL     /* tabela de cabecalhos de 12 B (ondas 384+i; reg 2 = 10h seleciona o banco 4) */

/* mapper e OPL4 (mapper.s, opl.s) */
extern void mp_rd(void);
extern u8 mp_buf[256];
extern void o_wr(u8 reg, u8 val);
extern volatile u8 fm_np;

/* funcoes e variaveis do principal que os overlays usam (nao sao static de proposito) */
extern u16 cblk;
extern u8 getb(u32 pos);
extern u16 rd16(u32 p);
extern u32 rd32(u32 p);
extern u32 skipcp(u32 p, u32 lim, char *d);
extern void opl_addr(u32 a);
extern u8 opl_detect(void);
extern u8 want_all, opl_ok;
extern u32 nframes, data_off;
extern u8 np, fxfmt, fmt_ch, ymt_on, ymt_ver;
extern u16 song_rate;
extern u32 song_clock;
extern u8 mix_on;
extern void pcm_vu(u8 v, u8 vol, u16 rate);   /* principal: alimenta fm_o (sombra do PSG) para o espectro e os medidores da tela: vol 0..15, rate = taxa da amostra */
extern u16 mix_f0;
volatile __at (0xFFE8) u8 RG9SAV;   /* espelho do R9 do VDP: bit 1 = 50 Hz */
extern void o_wait(u8 n);            /* opl.s: DI, arma o timer 1 do OPL4 (n contagens de ~80,7 us, n <= 250), espera o flag, para e EI */
extern u16 o_cal(u8 n);               /* opl.s: contagens do timer 1 do OPL4 em n quadros de video */
extern void o_put6(void);            /* opl.s: escreve o_n bytes (<= 256) de mp_buf, xor o_x, na SRAM do OPL4 */
extern u16 o_n;
extern u8 o_x;
extern void pcm_hdr(u8 slot, u32 a, u16 loopst, u16 endc);   /* principal: cabecalho de onda de 12 B (slot = numero - 384) */
extern void pcm_pitch(u8 ch, u16 f, u8 shift);                /* principal: altura (taxa = f * 2^shift) nos registradores 20h/38h do canal */

/* overlay do YMT: tabela de saltos em C000h (ovy.s) */
#define PCMY_OPEN   ((const char *(*)(u32))0xC000)       /* abre/prepara o YMT; 0 = ok, senao a mensagem de erro */
#define PCMY_FRAME  ((void (*)(u16))0xC003)
#define PCMY_RESET  ((void (*)(void))0xC006)
/* overlay do MIX1: tabela de saltos em C000h (ovm.s) */
#define PCMM_OPEN   ((const char *(*)(u32))0xC000)
#define PCMM_FRAME  ((void (*)(u16))0xC003)
#define PCMM_BEGIN  ((void (*)(u32))0xC006)                   /* inicio da musica ou do laco no quadro f */
#define PCMM_RESUME ((void (*)(u32))0xC009)                   /* depois da pausa */
#define PCM_SLOT    3328                                  /* bytes reservados para cada overlay de PCM na cauda do .COM */
#endif