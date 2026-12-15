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
