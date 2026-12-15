/* PC replacement for the PsyQ <rand.h>. The PsyQ generator (not the C
 * runtime's) so random sequences match the PS1. */
#ifndef PSX_RAND_H
#define PSX_RAND_H
#include <stdlib.h>
#include "psxapi.h"
#undef RAND_MAX
#define RAND_MAX 32767
PSXAPI int psx_rand(void);
PSXAPI void psx_srand(unsigned int seed);
#define rand psx_rand
#define srand psx_srand
#endif
