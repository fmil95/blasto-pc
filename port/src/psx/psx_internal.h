/*
 * psx_internal.h: shared state of the PC platform layer (psx.dll).
 *
 * Threads:
 *  - the game thread runs the overlay (the PS1 CPU's main program);
 *  - the hardware thread owns the window, the 60 Hz clock, presentation and
 *    input, and delivers "interrupts": the callbacks the PS1 ran from
 *    interrupt handlers (VSync, CD, DrawSync, MDEC).
 * An interrupt is delivered only while the game thread is parked in a
 * library wait, or after suspending it at a point where its instruction
 * pointer is inside the overlay's own code (never inside psx.dll or the C
 * runtime), and never inside EnterCriticalSection/ExitCriticalSection. That
 * is the PS1 model: interrupts preempt the game code, not the BIOS.
 */
#ifndef PSX_INTERNAL_H
#define PSX_INTERNAL_H

#include <stdint.h>
#include <sys/types.h>
#include "psxapi.h"

/* ---- platform.c ------------------------------------------------------ */

/* Vertical blanks delivered since start. */
extern volatile uint32_t psx_vblank_count;
/* Seconds since start (high-resolution clock). */
double psx_time(void);
/* Game thread: gives a pending interrupt the chance to run (non-blocking
 * library polls call this). */
void psx_safe_point(void);
/* Game thread: parks until cond(arg) is true, letting interrupts run. */
void psx_park_until(int (*cond)(void *), void *arg);
/* Any thread: an interrupt source has something to deliver. */
void psx_irq_raise(void);
__declspec(noreturn) void psx_fatal(const char *fmt, ...);
PSXAPI void psx_log(const char *fmt, ...);
const char *psx_disc_path(void);
const char *psx_base_dir(void);

/* Interrupt sources: each has a "pending" test and a delivery function,
 * called on the hardware thread while the game is stopped. */
int psx_cd_irq_pending(void);
void psx_cd_irq(void);
int psx_gpu_irq_pending(void);
void psx_gpu_irq(void);
int psx_mdec_irq_pending(void);
void psx_mdec_irq(void);

void psx_etc_vblank(void); /* runs the VSync callbacks */
void psx_pad_vblank(void); /* fills the InitPAD buffers */
void psx_snd_vblank(void); /* sequencer tick */

/* Reset between overlays (RunExecutable). */
void psx_etc_reset(void);
void psx_cd_reset(void);
void psx_gpu_reset(void);
void psx_mdec_reset(void);

/* ---- render (render_soft.c; later a hardware backend) ---------------- */
/* The renderer receives decoded GPU work in VRAM coordinates; everything
 * above it (primitive decoding, environments, ordering tables) is shared by
 * every backend. */
typedef struct
{
    int x, y;
    uint8_t r, g, b;
    uint8_t u, v;
} GpuVertex;

typedef struct
{
    int clip_x0, clip_y0, clip_x1, clip_y1; /* draw area, inclusive */
    int textured;  /* sample the texture page */
    int raw;       /* textured without colour modulation */
    int gouraud;   /* per-vertex colours */
    int semi;      /* semi-transparent */
    int abr;       /* blending mode 0..3 */
    int tpage_x, tpage_y, tex_mode; /* tex_mode: 0 4-bit, 1 8-bit, 2 15-bit */
    int clut_x, clut_y;
    int tw_mask_x, tw_mask_y, tw_off_x, tw_off_y; /* texture window, in pixels */
    int dither;
    int set_mask, check_mask;
} GpuState;

void render_init(void);
uint16_t *render_vram(void); /* 1024x512, 15-bit */
void render_fill(int x, int y, int w, int h, uint16_t color);
void render_triangle(const GpuState *st, const GpuVertex *v0, const GpuVertex *v1, const GpuVertex *v2);
void render_rect(const GpuState *st, int x, int y, int w, int h, const GpuVertex *c);
void render_line(const GpuState *st, const GpuVertex *v0, const GpuVertex *v1);
/* Converts the display area to 32-bit XRGB for the window. */
void render_scanout(uint32_t *dst, int dst_pitch, int x, int y, int w, int h, int rgb24);

/* ---- libgpu.c: what the window shows ----------------------------------- */
/* Fills `dst` (up to 640x512) with the displayed area; returns 0 when the
 * display is off. */
int psx_gpu_scanout(uint32_t *dst, int *w, int *h);

/* ---- audio_out.c: starts the sound output thread ------------------------- */
void psx_audio_start(void);

/* ---- pad.c --------------------------------------------------------------- */
void psx_pad_key(int vk, int down);

/* ---- libapi.c (events) ----------------------------------------------------- */
void psx_events_deliver(unsigned long desc, unsigned long spec);

/* ---- gte.c ------------------------------------------------------------------- */
void psx_gte_init(void);

#endif /* PSX_INTERNAL_H */
