/*
 * frontend_pc.c: what FRONTEND.EXE got from its fixed PS1 memory map or
 * from hand-written assembly, provided natively for the PC overlay.
 */
#include <string.h>
/* no windows.h: it clashes with the PsyQ names */
#include "common.h"
#include "psyq.h"
#include "psxpc.h"
#include "../../../decomp/src/engine/script.h"

extern char __ImageBase; /* start of this DLL, from the linker */

/* The primitive buffers (0x80010100 on the PS1, see display.h). */
u8 D_80010100[0x24700];

/* The running script ($s7 on the PS1, see script.h). */
Script *script;

/* memset (src/frontend/memset.s). */
void *func_8005EAD0(void *dst, s32 c, u32 size)
{
    return memset(dst, c, size);
}

void overlay_main(void);

/* skip_intros=1 in blasto.ini (the launcher's "Skip to Menu"): the front end
 * starts at the title menu, with no logos or intro movie (main.c). */
int pc_skip_intros(void)
{
    return psx_setting("skip_intros", 0) == 1;
}

/* The first fade (func_8003C2D8) adds primitives before the ordering-table
 * pointer is set: on the PS1 the links go to address 0, a harmless word of
 * kernel RAM. Here they go to this word instead. */
extern u_long *D_80083C1C;
static u_long null_ot[2];

/* Called by the host: primitives are linked relative to this image. */
__declspec(dllexport) void overlay_entry(void)
{
    psx_prim_base = (u_char *)&__ImageBase;
    D_80083C1C = null_ot;
    psx_set_low_ram(D_80010100);
    overlay_main();
}
