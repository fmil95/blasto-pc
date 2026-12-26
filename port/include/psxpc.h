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
PSXAPI double psx_time(void); /* seconds since start (high-resolution clock) */

/* The same, from sector `lba` on. */
PSXAPI int psx_read_disc_at(int lba, unsigned int offset, void *dst, unsigned int size);
/* Texture memory of the PC's own (hardware renderer): banks 1 to PSX_BANKS, each as large as
 * the PS1's VRAM. A polygon uses bank n for its texture and CLUT with n << PSX_BANK_SHIFT in
 * its tpage and PSX_BANK_CLUT in its CLUT, bits the PS1 has no use for. */
#define PSX_BANKS 15
#define PSX_BANK_SHIFT 12
#define PSX_BANK_CLUT 0x8000
PSXAPI void psx_bank_load(int bank, int x, int y, int w, int h, const void *data);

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
    float x, y, z; /* screen position as the GTE has it, and depth: negative behind the camera, never 0 */
    float mx, my, mz; /* the same, halfway from the last step (tween.c) */
    unsigned int word;
    int scale; /* of the depth: 1 + the shift that makes it the level's, or 0 for what has a place of its own */
    int ok;
} PsxExact;
/* The scale (PsxExact) of what is projected from now on. */
PSXAPI void psx_exact_scale(int scale);
#define PSX_EXACT_BEHIND 32 /* added for what whatever is nearer hides, even if only by a little */
#define PSX_EXACT_FIXED 64 /* added for what holds still, where only what lies in the plane of something nearer may be over it */
#define PSX_EXACT_FADES 16 /* added for what goes over into the sky, at psx_exact_fade's distances */
#define PSX_EXACT_HELD 8 /* added for what is held right in front of the camera: a tiny model, whose units are not the level's */
#define PSX_EXACT_GLOW 97 /* of a light, instead: what is nearer hides it, little by little (psx_exact_glow) */
#define PSX_EXACT_WORLD 4 /* of what is no model: the level's own units, 8 for one of depth */
/* The depths where PSX_EXACT_FADES begins and is complete: nothing is left there but what
 * was drawn before the first of these, the sky. */
PSXAPI void psx_exact_fade(float from, float to);
/* A projected word was stored at p, or read from it. */
PSXAPI void psx_exact_store(const void *p, unsigned int word, const PsxExact *e);
PSXAPI int psx_exact_load(const void *p, unsigned int word, PsxExact *e);
/* *dst was copied from *src. */
PSXAPI void psx_exact_copy(const void *dst, const void *src);
/* *dst is *src moved by whole pixels. */
PSXAPI void psx_exact_moved(const void *dst, const void *src);
/* The same, and what was meant is dx, dy. */
PSXAPI void psx_exact_moved_by(const void *dst, const void *src, float dx, float dy);
/* gte_ldsxy3 of the words at a, b and c. */
PSXAPI void psx_exact_ldsxy3(const void *a, const void *b, const void *c);
/* The translation just loaded is matrix m * vector v / 4096: keeps what the
 * division dropped, up to a unit, which would open cracks between models. */
PSXAPI void psx_exact_ldtr(const void *m, const void *v);
/* The depth of the one at p; 0 without one. */
PSXAPI float psx_exact_depth(const void *p);
/* Whether the word at p has an exact position. */
PSXAPI int psx_exact_has(const void *p);
/* To the translation loaded: a fraction of a unit, in 4096ths. */
PSXAPI void psx_exact_addtr(float x, float y, float z);
PSXAPI int psx_exact_enabled(void); /* is stable geometry on? */
PSXAPI void psx_exact_move(PsxExact *e, unsigned int was, unsigned int now);
/* The GTE's SXY register r (12 to 14) was read, or written. */
PSXAPI void psx_exact_mfc2(int r, PsxExact *e);
PSXAPI void psx_exact_mtc2(int r, const PsxExact *e);
/* SXY2 is the middle of the edge between the vertices stored at a and b. */
PSXAPI void psx_exact_middle(const void *a, const void *b);
/* The vertex just projected is at x, y in the shadow's picture, seen from above. */
PSXAPI void psx_exact_shadow_at(int x, int y);
/* `word` places the vertex e in that picture, by half its x and an eighth of its depth: e becomes that place. */
PSXAPI void psx_exact_shadow(PsxExact *e, unsigned int word);

/* 60 FPS (tween.c). Once a step, when the camera is known: its matrix (level to
 * view) and place. */
PSXAPI void psx_tween_camera(const void *matrix, int x, int y, int z);
/* No picture halfway to this step after all. */
PSXAPI void psx_tween_none(void);
/* `matrix`, about to be loaded into the GTE or just loaded, places what a and b
 * name: the same names in the step before say where it was. */
PSXAPI void psx_tween_matrix(const void *matrix, const void *a, int b);
/* The game projects sprites from `times` as far as they are, in the same direction: until it says 1 again. */
PSXAPI void psx_tween_depth(int times);
/* The words at p, `n` of them every `stride` bytes, were put around the point at
 * `src` (where a projected word was stored), or around the last one projected
 * if src is NULL: they move with it. */
PSXAPI void psx_tween_anchor(const void *p, int n, int stride, const void *src);
/* The same words are on the screen, and moved dx, dy pixels in this step. */
PSXAPI void psx_tween_moved(const void *p, int n, int stride, int dx, int dy);
/* The same for a light's glow, flat around its point: what is in front of that point hides it. The
 * point was projected from `times` as far as it is. */
PSXAPI void psx_exact_glow(const void *p, int n, int stride, const void *src, int times);
/* The word at p stands for x, y, and for mx, my in the picture halfway from the last step. Nothing hides it. */
PSXAPI void psx_exact_at(const void *p, float x, float y, float mx, float my);
PSXAPI int psx_tween_enabled(void); /* is there a picture between each two of the game's? */

#endif /* PSXPC_H */
