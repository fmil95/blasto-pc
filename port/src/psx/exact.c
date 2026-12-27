/*
 * exact.c: stable geometry (stable_geometry=1).
 *
 * The GTE rounds a projected vertex to a whole pixel and drops its depth, so
 * on the PS1 models wobble and textures bend. Here each vertex the GTE
 * projects also keeps its exact position and depth, on the side: when its
 * packed x, y word is stored, they are remembered for that address and that
 * value, and the polygon decoder (libgpu.c) asks for them by the address of
 * the packet's word. The game's own data is never changed, and a word nobody
 * projected (a sprite, the HUD) simply has none.
 */
#include <emmintrin.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "psx_internal.h"

int psx_exact_on, psx_exact_draw = 1, psx_fps60 = 1;
float psx_fade_from, psx_fade_to = 1;

typedef struct
{
    uint32_t tag; /* what is not in the slot's own number of the address, the scale and the frame */
    uint32_t word;
    float x, y, z;
    float mx, my, mz;
} Slot;

/* One for each word of the game's image, as its packets and what they are made
 * from are all in it: any two that shared a slot would lose vertices to each other, and
 * polygons drawn with rounded corners leave lines between them and the ones next to them.
 * The stack, where polygons are also made, has slots of its own. */
#define OTHERS (1 << 18)
static Slot others[OTHERS]; /* by address, 1 MB of consecutive words */
static Slot *slots;
static uint32_t image, image_size;
static uint32_t frame = 2;
#define ADDR_TAG(p) ((uint32_t)(size_t)(p) >> 20) /* what the slot does not say: 12 bits */
#define ADDR_BITS   4095
#define SCALE_BITS  (127 << 12) /* up to PSX_EXACT_FIXED + PSX_EXACT_BEHIND + 16 */
#define ANCHORED    127 /* a scale: no exact position, and mx, my are how far away the halfway one is */
#define TAG(p, f)   (ADDR_TAG(p) | (f) << 19)

/* the running overlay's image is at `base`; called before it projects anything */
void psx_exact_init(const void *base, uint32_t size)
{
    free(slots);
    image_size = 0;
    slots = calloc(size / 4 + 1, sizeof(*slots)); /* only the pages used take memory */
    if (slots != NULL)
    {
        image = (uint32_t)(size_t)base;
        image_size = size;
    }
}

static __forceinline Slot *slot(const void *p)
{
    uint32_t at = (uint32_t)(size_t)p - image;

    return at < image_size ? &slots[at >> 2] : &others[((uint32_t)(size_t)p >> 2) & (OTHERS - 1)];
}

/* The display switched: what was stored two frames ago is forgotten. */
void psx_exact_frame(void)
{
    frame++;
}

void psx_exact_store(const void *p, uint32_t word, const PsxExact *e)
{
    Slot *s;

    if (!psx_exact_on)
    {
        return;
    }
    s = slot(p);
    if (e->ok && e->word == word)
    {
        s->tag = TAG(p, frame) | (uint32_t)e->scale << 12;
        s->word = word;
        s->x = e->x;
        s->y = e->y;
        s->z = e->z;
        s->mx = e->mx;
        s->my = e->my;
        s->mz = e->mz;
    }
    else if ((s->tag & ADDR_BITS) == ADDR_TAG(p))
    {
        s->tag = 0;
    }
}

int psx_exact_load(const void *p, uint32_t word, PsxExact *e)
{
    const Slot *s;
    uint32_t tag;

    e->ok = 0;
    if (!psx_exact_on)
    {
        return 0;
    }
    s = slot(p);
    tag = s->tag & ~SCALE_BITS;
    if (s->word == word && (tag == TAG(p, frame) || tag == TAG(p, frame - 1)) && (s->tag & SCALE_BITS) != ANCHORED << 12)
    {
        e->x = s->x;
        e->y = s->y;
        e->z = s->z;
        e->mx = s->mx;
        e->my = s->my;
        e->mz = s->mz;
        e->word = word;
        e->scale = (int)(s->tag >> 12 & 127);
        e->ok = 1;
    }
    return e->ok;
}

void psx_exact_soon(const void *p)
{
    const char *s;
    int i;

    if (psx_exact_on)
    {
        s = (const char *)slot(p);
        for (i = 0; i < 7; i++) /* 13 words, of a quad with textures and colors */
        {
            _mm_prefetch(s + i * 64, _MM_HINT_T0);
        }
    }
}

void psx_exact_copy(const void *dst, const void *src)
{
    PsxExact e;

    psx_exact_load(src, *(const uint32_t *)src, &e);
    psx_exact_store(dst, *(const uint32_t *)dst, &e);
}

void psx_exact_moved(const void *dst, const void *src)
{
    uint32_t was = *(const uint32_t *)src, now = *(const uint32_t *)dst;
    PsxExact e;

    psx_exact_load(src, was, &e);
    psx_exact_move(&e, was, now);
    psx_exact_store(dst, now, &e);
}

void psx_exact_moved_by(const void *dst, const void *src, float dx, float dy)
{
    uint32_t was = *(const uint32_t *)src, now = *(const uint32_t *)dst;
    PsxExact e;

    psx_exact_load(src, was, &e);
    e.x += dx;
    e.y += dy;
    e.mx += dx;
    e.my += dy;
    e.word = now;
    psx_exact_store(dst, now, &e);
}

void psx_exact_fade(float from, float to)
{
    psx_fade_from = from;
    psx_fade_to = to > from ? to : from + 1;
}

int psx_exact_enabled(void)
{
    return psx_exact_draw;
}

int psx_exact_has(const void *p)
{
    PsxExact e;

    return psx_exact_draw && psx_exact_load(p, *(const uint32_t *)p, &e);
}

float psx_exact_depth(const void *p)
{
    PsxExact e;

    return psx_exact_draw && psx_exact_load(p, *(const uint32_t *)p, &e) ? e.z : 0;
}

/* The game moved a vertex held in a register by whole pixels. */
void psx_exact_move(PsxExact *e, uint32_t was, uint32_t now)
{
    if (e->ok && e->word == was)
    {
        int dx = (int16_t)now - (int16_t)was, dy = (int16_t)(now >> 16) - (int16_t)(was >> 16);

        e->x += dx;
        e->y += dy;
        e->mx += dx;
        e->my += dy;
        e->word = now;
    }
}

/* ---- halfway from the last step (tween.c) ------------------------------------------ */

static uint32_t moved_word(uint32_t word, float dx, float dy)
{
    int x = (int16_t)word + (int)(dx < 0 ? dx - 0.5f : dx + 0.5f);
    int y = (int16_t)(word >> 16) + (int)(dy < 0 ? dy - 0.5f : dy + 0.5f);

    return (uint32_t)(uint16_t)y << 16 | (uint16_t)x;
}

/* The word at p in the halfway picture. 2 if e has its exact position there, 1 if only
 * the word is known, 0 if nothing is. */
int psx_exact_middle_word(const void *p, uint32_t word, PsxExact *e, uint32_t *middle)
{
    const Slot *s;
    uint32_t tag;

    *middle = word;
    if (psx_exact_load(p, word, e))
    {
        e->x = e->mx;
        e->y = e->my;
        e->z = e->mz;
        *middle = psx_gte_middle_word(e->mx, e->my, e->mz);
        return 2;
    }
    s = slot(p);
    tag = s->tag & ~SCALE_BITS;
    if (s->word == word && (tag == TAG(p, frame) || tag == TAG(p, frame - 1)))
    {
        *middle = moved_word(word, s->mx, s->my);
        return 1;
    }
    return 0;
}

static void anchor(const void *p, int n, int stride, float dx, float dy)
{
    int i;

    for (i = 0; i < n; i++)
    {
        const uint32_t *w = (const uint32_t *)((const char *)p + i * stride);
        Slot *s = slot(w);

        s->tag = TAG(w, frame) | ANCHORED << 12;
        s->word = *w;
        s->mx = dx;
        s->my = dy;
    }
}

#define SHADOW_Z    4096.0f /* of what is flat, as the shadow's picture: any depth, the same for all of it */
#define ANCHOR_MOVE 160 /* pixels in half a step */

void psx_tween_anchor(const void *p, int n, int stride, const void *src)
{
    PsxExact e;

    if (!psx_fps60)
    {
        return;
    }
    if (src != NULL)
    {
        psx_exact_load(src, *(const uint32_t *)src, &e);
    }
    else
    {
        psx_exact_mfc2(14, &e);
    }
    /* next to the camera the GTE's position is cut to its range, and a move says nothing */
    if (e.ok && psx_gte_seen(e.z) && psx_gte_seen(e.mz) && e.mx - e.x < ANCHOR_MOVE && e.x - e.mx < ANCHOR_MOVE &&
        e.my - e.y < ANCHOR_MOVE && e.y - e.my < ANCHOR_MOVE)
    {
        anchor(p, n, stride, e.mx - e.x, e.my - e.y);
    }
}

void psx_exact_glow(const void *p, int n, int stride, const void *src, int times)
{
    PsxExact e;
    float dx = 0, dy = 0, rest_x, rest_y;
    int i;

    if (psx_exact_draw)
    {
        psx_exact_load(src, *(const uint32_t *)src, &e);
    }
    if (!psx_exact_draw || !e.ok || e.z < times * 8)
    {
        psx_tween_anchor(p, n, stride, src);
        return;
    }
    if (psx_gte_seen(e.z) && psx_gte_seen(e.mz) && e.mx - e.x < ANCHOR_MOVE && e.x - e.mx < ANCHOR_MOVE &&
        e.my - e.y < ANCHOR_MOVE && e.y - e.my < ANCHOR_MOVE)
    {
        dx = e.mx - e.x;
        dy = e.my - e.y;
    }
    else
    {
        e.mz = e.z;
    }
    e.z /= times * 8; /* the level's units, as PSX_EXACT_WORLD has them */
    e.mz /= times * 8;
    e.scale = PSX_EXACT_GLOW;
    /* what the point's word dropped */
    rest_x = e.x - (int16_t)e.word;
    rest_y = e.y - (int16_t)(e.word >> 16);
    if (!(rest_x > -2 && rest_x < 2 && rest_y > -2 && rest_y < 2))
    {
        rest_x = rest_y = 0;
    }
    for (i = 0; i < n; i++)
    {
        const uint32_t *w = (const uint32_t *)((const char *)p + i * stride);

        e.word = *w;
        e.x = (int16_t)*w + rest_x;
        e.y = (int16_t)(*w >> 16) + rest_y;
        e.mx = e.x + dx;
        e.my = e.y + dy;
        psx_exact_store(w, *w, &e);
    }
}

void psx_exact_at(const void *p, float x, float y, float mx, float my)
{
    PsxExact e;

    if (!psx_exact_draw)
    {
        if (psx_fps60)
        {
            anchor(p, 1, 4, mx - x, my - y);
        }
        return;
    }
    e.x = x;
    e.y = y;
    e.mx = mx;
    e.my = my;
    e.z = e.mz = SHADOW_Z;
    e.word = *(const uint32_t *)p;
    e.scale = 0;
    e.ok = 1;
    psx_exact_store(p, e.word, &e);
}

/* A model's shadow is its polygons drawn into a picture of their own (gtedraw.s), around the model. */
static PsxExact shadow_at;
static int shadow_x, shadow_y;

void psx_exact_shadow_at(int x, int y)
{
    psx_exact_mfc2(14, &shadow_at);
    shadow_x = x;
    shadow_y = y;
}

void psx_exact_shadow(PsxExact *e, uint32_t word)
{
    const PsxExact *c = &shadow_at;

    if (!e->ok || !c->ok || !psx_gte_seen(e->z) || !psx_gte_seen(e->mz) || !psx_gte_seen(c->z) || !psx_gte_seen(c->mz))
    {
        e->ok = 0;
        return;
    }
    e->word = word;
    if (!psx_exact_draw)
    {
        e->mx = ((e->mx - e->x) - (c->mx - c->x)) / 2;
        e->my = ((c->mz - c->z) - (e->mz - e->z)) / 8;
        e->scale = ANCHORED;
        return;
    }
    e->x = shadow_x + (e->x - c->x) / 2;
    e->y = shadow_y - (e->z - c->z) / 8;
    e->mx = shadow_x + (e->mx - c->mx) / 2;
    e->my = shadow_y - (e->mz - c->mz) / 8;
    e->z = e->mz = SHADOW_Z;
    e->scale = 0;
}

void psx_tween_moved(const void *p, int n, int stride, int dx, int dy)
{
    if (psx_fps60)
    {
        anchor(p, n, stride, -dx / 2.0f, -dy / 2.0f);
    }
}
