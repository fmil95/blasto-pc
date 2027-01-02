/*
 * PC replacement for the PsyQ <libetc.h>: vertical sync, interrupt
 * callbacks and video mode. The host drives the 60 Hz frame clock.
 */
#ifndef PSX_LIBETC_H
#define PSX_LIBETC_H

#include <sys/types.h>
#include "psxapi.h"

#define MODE_NTSC 0
#define MODE_PAL  1

/* The buttons in the word PadRead gives for a controller. */
#define PADLup    (1 << 12)
#define PADLright (1 << 13)
#define PADLdown  (1 << 14)
#define PADLleft  (1 << 15)
#define PADRup    (1 << 4)
#define PADRright (1 << 5)
#define PADRdown  (1 << 6)
#define PADRleft  (1 << 7)
#define PADL1     (1 << 2)
#define PADL2     (1 << 0)
#define PADR1     (1 << 3)
#define PADR2     (1 << 1)
#define PADstart  (1 << 11)
#define PADselect (1 << 8)

/* The word `offset` of the scratchpad (common.h has the buffer). */
#define getScratchAddr(offset) ((u_long *)SCRATCHPAD_ADDR((offset) * 4))

PSXAPI int VSync(int mode);
PSXAPI int VSyncCallback(void (*f)());
PSXAPI int VSyncCallbacks(int ch, void (*f)());
PSXAPI int ResetCallback(void);
PSXAPI int StopCallback(void);
PSXAPI int RestartCallback(void);
PSXAPI int CheckCallback(void);
PSXAPI long SetVideoMode(long mode);
PSXAPI long GetVideoMode(void);

#endif /* PSX_LIBETC_H */
