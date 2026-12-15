/*
 * spu.c: the emulated SPU behind spu.h.
 *
 * Sound RAM, the voice registers and the sample allocator are in place.
 * The audio output (ADPCM decoding, ADSR, mixing into a waveOut stream)
 * is not written yet, so the game runs silent; voices report as sounding
 * from key on to key off.
 */
#include <string.h>

#include "psx_internal.h"
#include "spu.h"

typedef struct
{
    uint32_t start;
    uint16_t pitch;
    int16_t vol_l, vol_r;
    uint16_t adsr1, adsr2;
    int reverb;
    int on;
} Voice;

static uint8_t ram[SPU_RAM_SIZE];
static Voice voices[SPU_VOICES];
static int16_t master_l = 0x3FFF, master_r = 0x3FFF;

/* allocator: blocks after the first 0x1010 bytes (decode buffers and the
 * silent loop sample), sorted by address */
#define ALLOC_MAX 128
static struct
{
    uint32_t addr, size;
} blocks[ALLOC_MAX];
static int nblocks;

void spu_init(void)
{
    memset(ram, 0, sizeof(ram));
    memset(voices, 0, sizeof(voices));
    nblocks = 0;
}

void spu_upload(uint32_t addr, const void *data, uint32_t size)
{
    if (addr >= SPU_RAM_SIZE)
    {
        return;
    }
    if (size > SPU_RAM_SIZE - addr)
    {
        size = SPU_RAM_SIZE - addr;
    }
    memcpy(ram + addr, data, size);
}

uint32_t spu_alloc(uint32_t size)
{
    uint32_t addr = 0x1010;
    int i;

    size = (size + 15) & ~15u;
    for (i = 0; i <= nblocks; i++)
    {
        uint32_t end = i < nblocks ? blocks[i].addr : SPU_RAM_SIZE;
        if (end - addr >= size)
        {
            if (nblocks == ALLOC_MAX)
            {
                return 0;
            }
            memmove(&blocks[i + 1], &blocks[i], (nblocks - i) * sizeof(blocks[0]));
            blocks[i].addr = addr;
            blocks[i].size = size;
            nblocks++;
            return addr;
        }
        if (i < nblocks)
        {
            addr = blocks[i].addr + blocks[i].size;
        }
    }
    return 0;
}

void spu_free(uint32_t addr)
{
    int i;

    for (i = 0; i < nblocks; i++)
    {
        if (blocks[i].addr == addr)
        {
            memmove(&blocks[i], &blocks[i + 1], (nblocks - i - 1) * sizeof(blocks[0]));
            nblocks--;
            return;
        }
    }
}

void spu_voice_set_start(int v, uint32_t addr)
{
    if (v >= 0 && v < SPU_VOICES) voices[v].start = addr;
}

void spu_voice_set_pitch(int v, uint16_t pitch)
{
    if (v >= 0 && v < SPU_VOICES) voices[v].pitch = pitch;
}

void spu_voice_set_volume(int v, int16_t l, int16_t r)
{
    if (v >= 0 && v < SPU_VOICES)
    {
        voices[v].vol_l = l;
        voices[v].vol_r = r;
    }
}

void spu_voice_set_adsr(int v, uint16_t a1, uint16_t a2)
{
    if (v >= 0 && v < SPU_VOICES)
    {
        voices[v].adsr1 = a1;
        voices[v].adsr2 = a2;
    }
}

void spu_voice_set_reverb(int v, int on)
{
    if (v >= 0 && v < SPU_VOICES) voices[v].reverb = on;
}

void spu_voice_key_on(int v)
{
    if (v >= 0 && v < SPU_VOICES) voices[v].on = 1;
}

void spu_voice_key_off(int v)
{
    if (v >= 0 && v < SPU_VOICES) voices[v].on = 0;
}

int spu_voice_active(int v)
{
    return v >= 0 && v < SPU_VOICES && voices[v].on;
}

void spu_set_master_volume(int16_t l, int16_t r)
{
    master_l = l;
    master_r = r;
}

void spu_set_reverb(int type, int16_t dl, int16_t dr)
{
}

/* ---- libspu --------------------------------------------------------------- */

#include "libspu.h"

void SpuInit(void)
{
    spu_init();
}

void SpuQuit(void)
{
}

long SpuClearReverbWorkArea(long mode)
{
    return 0;
}
