/*
 * scenery.c: stable 3D's own copy of the level, for what the game has not loaded.
 *
 * The game has only the cells of the level around the player in memory, and a
 * polygon belongs to one cell: past the last one loaded the level ended in a
 * jagged edge. Here the whole of a level's file is read when it is first
 * drawn, and each of its cells is made ready to draw as func_8006A110 does,
 * without what starts with a cell: its objects are still the game's, and
 * begin when it loads the cell itself. The textures go to banks (psxpc.h),
 * as the PS1's VRAM has no room for them.
 */
#include <stdlib.h>
#include <string.h>
#include "common.h"
#include "psyq.h"
#include "../../../decomp/src/blasto/drawblf.h"
#include "psxpc.h"
#include "scenery.h"

#define LEVELS 3 /* the one played, the one next to it, and the last one */
#define BANKS  (PSX_BANKS / LEVELS)
#define BLOCKS (BANKS * 48) /* of 64 x 128 words: 16 in a row, and a bank has three rows; CLUTs are in the fourth */
#define CLUTS  (128 * 16) /* of 64 colours, in a bank */
#define TEXTURES 4096

/* An open file of the game's (cd.h, whose names clash with drawblf.h's). */
typedef struct
{
    u8 name[0x40];
    CdlFILE file;
    s32 at;
    s32 offset; /* from the sector */
} GameFile;

typedef struct
{
    u8 u, v;
    u16 tpage, clut;
} Texture;

typedef struct
{
    int lba, offset; /* of its file on the disc; lba 0: none */
    unsigned used;
    int cells;
    BlfItem *items;  /* one for each cell; buf is NULL if it has nothing, or cannot be drawn */
    u8 *data;        /* what they point into */
    int first_bank, blocks, cluts[BANKS];
    int block[3], next[3]; /* for textures of up to 32, 64 and 128: the block being filled, and the next place in it */
    Texture tex[TEXTURES];
} Scenery;

static Scenery levels[LEVELS];
static unsigned uses;

extern s32 D_800BFCD4[20]; /* the sizes of polygons by type */
extern void func_800595F4(void *p, s32 a);

static int find_place(Scenery *s, int w, int h, int *bank, int *x, int *y)
{
    int c = w <= 16 && h <= 32 ? 0 : w <= 32 && h <= 64 ? 1 : 2; /* w in words */
    int side = 4 >> c, at;

    if (w > 64 || h > 128)
    {
        return 0;
    }
    if (s->block[c] < 0 || s->next[c] == side * side)
    {
        if (s->blocks == BLOCKS)
        {
            return 0;
        }
        s->block[c] = s->blocks++;
        s->next[c] = 0;
    }
    at = s->next[c]++;
    *bank = s->first_bank + s->block[c] / 48;
    *x = s->block[c] % 16 * 64 + at % side * (64 / side);
    *y = s->block[c] % 48 / 16 * 128 + at / side * (128 / side);
    return 1;
}

static int load_texture(Scenery *s, const BlfImage *img, const u8 *data)
{
    Texture *t;
    int four = img->mode == 4;
    int w = four ? img->w >> 2 : img->w >> 1;
    int bank, x, y, n, size = four ? img->w * img->h >> 1 : img->w * img->h;

    t = &s->tex[img->unk6];
    if (t->tpage != 0)
    {
        return 1;
    }
    if (!find_place(s, w, img->h, &bank, &x, &y) || s->cluts[bank - s->first_bank] == CLUTS)
    {
        return 0;
    }
    n = s->cluts[bank - s->first_bank]++;
    psx_bank_load(bank, x, y, w, img->h, data);
    psx_bank_load(bank, n % 16 * 64, 384 + n / 16, four ? 16 : 64, 1, data + size);
    t->u = (x & 63) * (four ? 4 : 2);
    t->v = y & 255;
    t->tpage = GetTPage(!four, 1, x & 0x3C0, y & 0x100) | bank << PSX_BANK_SHIFT;
    t->clut = GetClut(n % 16 * 64, 384 + n / 16) | PSX_BANK_CLUT;
    return 1;
}

/* The polygons of a cell, as func_8006A110 leaves them. */
static int prepare(Scenery *s, BlfItem *o, const u8 *end)
{
    static const int types[3] = {1, 3, 17};
    const s16 count[3] = {o->unk8, o->unkA, o->unkC};
    const s16 marks[3] = {o->unkE, o->unk10, o->unk12};
    u8 *p = (u8 *)o->buf + 0x60;
    int i, k;

    for (k = 0; k < 3; k++)
    {
        int size = D_800BFCD4[types[k]];

        if (count[k] < 0 || marks[k] < 0 || p + count[k] * size + marks[k] * 0x20 > end)
        {
            return 0;
        }
        for (i = 0; i < count[k]; i++, p += size)
        {
            u8 *code = p + 0x23;

            *code = (*code >> 7) * 2 | (k == 0 ? 0x30 : 0x34);
            if (k != 0)
            {
                u16 n = *(u16 *)(p + 0x36);
                const Texture *t = &s->tex[n < TEXTURES ? n : 0];

                if (n >= TEXTURES || t->tpage == 0)
                {
                    return 0;
                }
                p[0x2C] += t->u;
                p[0x30] += t->u;
                p[0x34] += t->u;
                p[0x2D] += t->v;
                p[0x31] += t->v;
                p[0x35] += t->v;
                *(u16 *)(p + 0x32) = t->tpage;
                *(u16 *)(p + 0x2E) = t->clut;
            }
            func_800595F4(p, 0);
        }
        p += marks[k] * 0x20;
    }
    return 1;
}

static void load(Scenery *s, Grid *g, int lba, int offset, int size)
{
    u8 *file = malloc(size);
    int i, k, total = 0, bad = 0, found = 0;
    double start = psx_time();
    u8 *to;

    free(s->items);
    free(s->data);
    memset(s, 0, sizeof(*s));
    s->lba = lba;
    s->offset = offset;
    s->first_bank = 1 + (int)(s - levels) * BANKS;
    s->block[0] = s->block[1] = s->block[2] = -1;
    s->cells = g->dims[0] * g->dims[2];
    s->items = calloc(s->cells, sizeof(BlfItem));
    if (file == NULL || s->items == NULL || !psx_read_disc_at(lba, offset, file, size))
    {
        psx_log("scenery: cannot read the level (%d bytes at %d)\n", size, lba);
        s->cells = 0;
        free(file);
        return;
    }
    for (i = 0; i < s->cells; i++)
    {
        const Cell12 *c = &g->cells[i];

        if (c->unk4 > 0x60 && c->unk0 >= 0 && c->unk0 + c->unk4 + *(u8 *)&c->unk8 * 12 <= size)
        {
            total += (c->unk4 + 3) & ~3;
        }
    }
    s->data = to = malloc(total + 1);
    for (i = 0; i < s->cells && to != NULL; i++)
    {
        const Cell12 *c = &g->cells[i];
        BlfItem *o = &s->items[i];
        const u8 *from = file + c->unk0;
        const BlfImage *img = (const BlfImage *)(from + c->unk4);
        int images;

        if (c->unk4 <= 0x60 || c->unk0 < 0 || c->unk0 + c->unk4 + *(u8 *)&c->unk8 * 12 > size)
        {
            continue;
        }
        found++;
        images = *(s16 *)(from + 0x54);
        if (images > *(u8 *)&c->unk8)
        {
            images = *(u8 *)&c->unk8;
        }
        for (k = 0; k < images; k++, img++)
        {
            int at = *(s32 *)(from + 0x58) + img->offset;
            int need = img->mode == 4 ? (img->w * img->h >> 1) + 0x20 : img->w * img->h + 0x80;

            if (img->w > 0 && img->h > 0 && (u16)img->unk6 < TEXTURES && at >= 0 && at + need <= size)
            {
                load_texture(s, img, file + at);
            }
        }
        memcpy(to, from, c->unk4);
        o->buf = to;
        o->unk4 = *(s32 *)from;
        o->unk8 = *(s16 *)(from + 0x2E);
        o->unkA = *(s16 *)(from + 0x32);
        o->unkC = *(s16 *)(from + 0x4E);
        o->unkE = *(s16 *)(from + 0x06) - o->unk8;
        o->unk10 = *(s16 *)(from + 0x0A) - o->unkA;
        o->unk12 = *(s16 *)(from + 0x26) - o->unkC;
        o->x = i % g->dims[0];
        o->y = i / g->dims[0];
        if (!prepare(s, o, to + c->unk4))
        {
            o->buf = NULL;
            bad++;
        }
        to += (c->unk4 + 3) & ~3;
    }
    free(file);
    psx_log("scenery: %d x %d cells of %d, %d used, %d not drawn, %d of %d texture blocks, file %d KB, %.0f ms\n", g->dims[0],
            g->dims[2], g->dims[6], found, bad, s->blocks, BLOCKS, size / 1024, (psx_time() - start) * 1000);
}

BlfItem *pc_scenery(Grid *g, s32 x, s32 y)
{
    GameFile *f = (GameFile *)g->unk30;
    Scenery *s, *oldest = &levels[0];
    int lba, i;

    if (f == NULL)
    {
        return NULL;
    }
    lba = CdPosToInt(&f->file.pos);
    for (s = levels; s < levels + LEVELS; s++)
    {
        if (s->lba == lba && s->offset == f->offset)
        {
            break;
        }
        if (s->used < oldest->used)
        {
            oldest = s;
        }
    }
    if (s == levels + LEVELS)
    {
        s = oldest;
        load(s, g, lba, f->offset, f->file.size);
    }
    s->used = ++uses;
    i = y * g->dims[0] + x;
    return i < s->cells && s->items[i].buf != NULL ? &s->items[i] : NULL;
}
