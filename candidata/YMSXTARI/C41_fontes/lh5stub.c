/* lh5stub.c - no lugar do lh5.c nos builds de VERIFICACAO sem LHA (build.ps1 -NoLha): so arquivos sem compactacao. */
#include "lh5.h"
u16 lh5_left[1019];   /* o tocador usa estes 2 KB como buffers dos cursores */
u8 lh5_dtext[8192];   /* janela: so serve de buffer das amostras de digidrum */
u8 lh5_abort;
u8 lh5_decode(u32 origsize)
{
	(void)origsize;
	return 1;
}
