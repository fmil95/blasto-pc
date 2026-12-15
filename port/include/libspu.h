/* PC replacement for the PsyQ <libspu.h> (only what the game calls). */
#ifndef PSX_LIBSPU_H
#define PSX_LIBSPU_H
#include <sys/types.h>
#include "psxapi.h"
#define SPU_OFF 0
#define SPU_ON  1
PSXAPI void SpuInit(void);
PSXAPI void SpuQuit(void);
PSXAPI long SpuClearReverbWorkArea(long mode);
#endif
