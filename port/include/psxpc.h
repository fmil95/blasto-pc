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

/* Writes to blasto.log (and the debugger). */
PSXAPI void psx_log(const char *fmt, ...);

/* Copies `size` bytes at `offset` of the disc file `name` (e.g.
 * "BLASTO.EXE;1") into `dst`. Returns 0 if it cannot. */
PSXAPI int psx_read_disc_file(const char *name, unsigned int offset, void *dst, unsigned int size);

/* An overlay that keeps its own copy of the boot parameter block (because
 * its data points into it) names it here; it is copied back to
 * psx_boot_params when the next executable starts. */
PSXAPI void psx_set_boot_block(void *block);

/* The rest of low RAM, 0x80010100-0x80034800 on the PS1 (0x24700 bytes):
 * each executable hands the next one data there (a loaded save, the
 * game to be saved), since loading an executable left it alone. An
 * overlay names its copy at its start: it gets what the last executable
 * left, and what it leaves is kept when the next one starts. */
#define PSX_LOW_RAM_SIZE 0x24700
PSXAPI void psx_set_low_ram(void *block);

/* How far the mouse moved since the last call, turned into view angles
 * (4096 to a full turn) for aiming, in the game's own sense: yaw positive
 * to the right, pitch as the pad adds it (the pad's aim is inverted). Movement older than a few frames is dropped, so aiming
 * starts from where the view is. */
PSXAPI void psx_mouse_aim(int *yaw, int *pitch);

/* The number after `key=` in blasto.ini, or `fallback`. */
PSXAPI int psx_setting(const char *key, int fallback);

/* episode=N in blasto.ini (the game's own episode number, 0 to 24): the first
 * call returns it, later ones -1, so quitting to the menu and starting a new
 * game starts at the beginning. -1 too if there is none. */
PSXAPI int psx_take_start_episode(void);

/* Hor+ (platform.c): how wide the levels' picture is, 512 without it, and
 * where in VRAM (below the PS1's 512 lines) its buffer i, 0 or 1, is. */
PSXAPI int psx_wide_width(void);
PSXAPI void psx_wide_buffer(int i, int *x, int *y);

/* Stable geometry (exact.c): the exact position and depth of a projected
 * vertex, kept beside its packed 16-bit x, y (`word`). */
typedef struct PsxExact
{
    float x, y, z; /* screen position as the GTE has it, and depth */
    unsigned int word;
    int ok;
} PsxExact;
/* A projected word was stored at p, or read from it. */
PSXAPI void psx_exact_store(const void *p, unsigned int word, const PsxExact *e);
PSXAPI int psx_exact_load(const void *p, unsigned int word, PsxExact *e);
/* *dst was copied from *src. */
PSXAPI void psx_exact_copy(const void *dst, const void *src);
PSXAPI void psx_exact_move(PsxExact *e, unsigned int was, unsigned int now);
/* The GTE's SXY register r (12 to 14) was read, or written. */
PSXAPI void psx_exact_mfc2(int r, PsxExact *e);
PSXAPI void psx_exact_mtc2(int r, const PsxExact *e);
/* SXY2 is the middle of the edge between the vertices stored at a and b. */
PSXAPI void psx_exact_middle(const void *a, const void *b);

#endif /* PSXPC_H */
