/* scrtest.c - prototipo da tela do YMSXTARI: desenha o layout do PLAYER com dados de exemplo e espera uma tecla. */
#include "dosio.h"
#include "scr.h"

int main(void)
{
	u8 i, r;
	scr_open();
	scr_clear();
	scr_text(0, 0, "YMSXTARI", 8, 1);
	scr_text(0, 20, "PLAYING 5/20", 12, 0);
	scr_clock(1, 36);
	scr_text(1, 18, "YM6 50Hz", 14, 0);
	scr_text(2, 18, "2.0MHz", 14, 0);
	scr_text(3, 18, "LOOP ON", 14, 0);
	scr_progress(100);
	scr_text(5, 0, "Enjoy The Silence", 32, 1);
	scr_text(6, 0, "Depeche Mode", 32, 0);
	scr_text(7, 0, "The Best Of Vol.1", 32, 0);
	scr_text(8, 0, "VOICES", 6, 0); scr_text(8, 25, "LEVEL", 5, 0);
	for (i = 0; i < 24; i++) { sp_lvl[i] = (u8)((i * 7) % 49); sp_pk[i] = (u8)(sp_lvl[i] + 4); }
	me_lvl[0] = 40; me_pk[0] = 44; me_lvl[1] = 24; me_pk[1] = 30; me_lvl[2] = 8; me_pk[2] = 12;
	for (r = 0; r < 6; r++) scr_spec_row(r);
	scr_text(15, 0, "LOW", 3, 0); scr_text(15, 20, "HIGH", 4, 0); scr_text(15, 25, "A B C", 5, 0);
	scr_text(16, 0, "\\SDCC\\UI", 32, 1);
	scr_text(17, 0, "  Calvin Harris - Blame.mp3", 32, 0);
	scr_text(18, 0, "  Coldplay - A Sky Full Of Stars", 32, 0);
	scr_text(19, 0, "> Depeche Mode - Enjoy The Silence", 32, 1);
	scr_text(20, 0, "  Depeche Mode - Strangelove", 32, 0);
	scr_text(22, 0, "PLAY  SHF REP", 32, 0);
	scr_text(23, 0, "SPC PAUSE <> TRACK F4 BROWSE", 32, 0);
	bdos(8, 0);                         /* espera uma tecla (sem eco) */
	scr_close();
	return 0;
}
