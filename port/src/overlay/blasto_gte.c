/*
 * blasto_gte.c: the routines of src/blasto/gtedraw.s (hand-written GTE
 * drawing) for the PC overlay.
 *
 * Not ported yet: the drawing routines log their first call and draw
 * nothing, so the game runs without models and level geometry until they
 * are rewritten in C.
 */
#include "common.h"
#include "psyq.h"
#include "psxpc.h"


#define NOT_PORTED(name)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        static int logged;                                                                                             \
        if (!logged)                                                                                                   \
        {                                                                                                              \
            logged = 1;                                                                                                \
            psx_log("blasto: %s (gtedraw.s) is not ported yet\n", name);                                               \
        }                                                                                                              \
    } while (0)

/* Empty in the original too. */
void func_8007D5E8(void)
{
}

void func_8007D5F0(void)
{
}

/* A `break` stub: unreachable. */
void func_8007D5F8(void)
{
    NOT_PORTED("func_8007D5F8 (break 0x20E)");
}

/* render3d.c: object drawing. */
void func_8007CC2C(void *o, s32 b, void *c)
{
    NOT_PORTED("func_8007CC2C");
}

void func_8007D0EC(void *o, s32 b)
{
    NOT_PORTED("func_8007D0EC");
}

void func_8007D608(void *o, s32 n)
{
    NOT_PORTED("func_8007D608");
}

/* drawblf.c, effects.c: level block drawing. */
void func_8007DAE8(u8 *o, s32 a, s32 y, s32 b)
{
    NOT_PORTED("func_8007DAE8");
}

void func_8007E00C(u8 *o, s32 a, s32 y, s32 b)
{
    NOT_PORTED("func_8007E00C");
}

void func_8007E688(u8 *o, s32 a, s32 y, s32 b)
{
    NOT_PORTED("func_8007E688");
}

void func_8007F6F4(u8 *o, s32 a, s32 y, s32 b)
{
    NOT_PORTED("func_8007F6F4");
}

/* menu.c: a textured grid. */
void func_80080924(s32 clut, s32 tpage, s32 a, u32 rgb)
{
    NOT_PORTED("func_80080924");
}
