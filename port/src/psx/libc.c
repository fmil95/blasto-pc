/* libc.c: the PsyQ C library functions whose behaviour the game relies on. */
#include "rand.h"

#undef rand
#undef srand

static unsigned int next = 0x24040001;

/* PsyQ's generator, so random sequences match the PS1. */
int psx_rand(void)
{
    next = next * 1103515245 + 12345;
    return (next >> 16) & 0x7FFF;
}

void psx_srand(unsigned int seed)
{
    next = seed;
}
