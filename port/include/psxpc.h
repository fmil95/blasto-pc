/*
 * psxpc.h: services of the PC platform layer that have no PsyQ
 * equivalent. Only PLATFORM_PC code in the decomp includes it.
 */
#ifndef PSXPC_H
#define PSXPC_H

#include "psxapi.h"

/* Unload the running overlay and start the executable `name` (FRONTEND,
 * BLASTO, ...) the way the PS1 chain-loaded PS-EXEs. Does not return. */
PSXAPI __declspec(noreturn) void psx_run_executable(const char *name);

#endif /* PSXPC_H */
