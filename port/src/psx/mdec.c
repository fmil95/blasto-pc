/*
 * mdec.c: libpress (movie decoding).
 *
 * The call/callback contract is in place: DecDCTout finishes as an
 * interrupt and calls the output callback, which the movie player needs to
 * advance. The decoder itself (VLC + IDCT + YUV to RGB) is not written yet:
 * slices come out black.
 */
#include <string.h>

#include "libpress.h"
#include "psx_internal.h"

static void (*out_cb)(void);
static void (*in_cb)(void);
static u_long *out_buf;
static int out_words;
static volatile int out_pending;

void psx_mdec_reset(void)
{
    out_cb = NULL;
    in_cb = NULL;
    out_pending = 0;
}

int psx_mdec_irq_pending(void)
{
    return out_pending;
}

void psx_mdec_irq(void)
{
    if (out_pending)
    {
        out_pending = 0;
        memset(out_buf, 0, out_words * 4);
        if (out_cb != NULL)
        {
            out_cb();
        }
    }
}

void DecDCTReset(int mode)
{
    out_pending = 0;
}

DECDCTENV *DecDCTGetEnv(DECDCTENV *env)
{
    return env;
}

DECDCTENV *DecDCTPutEnv(DECDCTENV *env)
{
    return env;
}

int DecDCTBufSize(u_long *bs)
{
    return bs[0] & 0xFFFF;
}

void DecDCTvlcBuild(u_short *table)
{
}

int DecDCTvlc2(u_long *bs, u_long *buf, DECDCTTAB table)
{
    return 0;
}

void DecDCTin(u_long *buf, int mode)
{
}

void DecDCTout(u_long *buf, int size)
{
    out_buf = buf;
    out_words = size;
    out_pending = 1;
    psx_irq_raise();
}

int DecDCTinSync(int mode)
{
    return 0;
}

static int out_idle(void *unused)
{
    return !out_pending;
}

int DecDCToutSync(int mode)
{
    if (mode == 0)
    {
        psx_park_until(out_idle, NULL);
    }
    return out_pending;
}

int DecDCTinCallback(void (*func)())
{
    in_cb = (void (*)(void))func;
    return 0;
}

int DecDCToutCallback(void (*func)())
{
    out_cb = (void (*)(void))func;
    return 0;
}
