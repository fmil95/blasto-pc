/*
 * spu.c: the emulated SPU behind spu.h.
 *
 * 24 voices play 4-bit ADPCM from a 512 KB sound RAM at 44100 Hz, with the
 * hardware's block flags (loop start/end/repeat), 12-bit pitch counters,
 * the ADSR envelope generator and per-voice volumes. CD audio (decoded XA
 * from cd.c) arrives through spu_cd_input and is mixed like the console's
 * CD input. Not emulated: reverb, noise, pitch modulation, the gaussian
 * interpolation filter (linear interpolation is used).
 *
 * The game and hardware threads change voices while the audio thread
 * renders, so everything here is under one lock.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string.h>

#include "psx_internal.h"
#include "spu.h"

/* ---- state ----------------------------------------------------------- */

enum
{
    ENV_OFF,
    ENV_ATTACK,
    ENV_DECAY,
    ENV_SUSTAIN,
    ENV_RELEASE
};

typedef struct
{
    /* registers */
    uint32_t start;
    uint32_t repeat;
    uint16_t pitch;
    int16_t vol_l, vol_r;
    uint16_t adsr1, adsr2;
    int reverb;

    /* playback */
    uint32_t addr;       /* current block */
    uint32_t counter;    /* 12.12 position inside the decoded block */
    int16_t block[28];
    int16_t prev[2];     /* last two decoded samples, for the filter */
    int16_t last;        /* last sample of the previous block, for interpolation */
    int block_flags;

    /* envelope */
    int phase;
    int32_t level;
    int32_t env_counter;
} Voice;

static CRITICAL_SECTION lock;
static int lock_ready;
static uint8_t ram[SPU_RAM_SIZE];
static Voice voices[SPU_VOICES];
static int16_t master_l = 0x3FFF, master_r = 0x3FFF;

/* CD audio input: a ring of stereo frames at the source rate */
#define CD_RING 32768
static int16_t cd_ring[CD_RING][2];
static uint32_t cd_read, cd_write; /* positions in frames */
static uint32_t cd_frac;           /* 16.16 resampling phase */
static uint32_t cd_rate = 37800;
static int16_t cd_vol_l, cd_vol_r = 0;
static int cd_mute;

static void lock_init(void)
{
    if (!lock_ready)
    {
        InitializeCriticalSection(&lock);
        lock_ready = 1;
    }
}

#define LOCK() EnterCriticalSection(&lock)
#define UNLOCK() LeaveCriticalSection(&lock)

/* ---- allocator --------------------------------------------------------- */

/* blocks after the first 0x1010 bytes (the hardware's capture buffers and
 * a silent loop), sorted by address */
#define ALLOC_MAX 128
static struct
{
    uint32_t addr, size;
} blocks[ALLOC_MAX];
static int nblocks;

void spu_init(void)
{
    lock_init();
    LOCK();
    memset(ram, 0, sizeof(ram));
    memset(voices, 0, sizeof(voices));
    nblocks = 0;
    UNLOCK();
}

void spu_upload(uint32_t addr, const void *data, uint32_t size)
{
    lock_init();
    if (addr >= SPU_RAM_SIZE)
    {
        return;
    }
    if (size > SPU_RAM_SIZE - addr)
    {
        size = SPU_RAM_SIZE - addr;
    }
    LOCK();
    memcpy(ram + addr, data, size);
    UNLOCK();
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

/* ---- ADPCM --------------------------------------------------------------- */

static const int filter_k0[5] = {0, 60, 115, 98, 122};
static const int filter_k1[5] = {0, 0, -52, -55, -60};

static void decode_block(Voice *v)
{
    const uint8_t *b = &ram[v->addr & (SPU_RAM_SIZE - 1) & ~15u];
    int shift = b[0] & 0x0F, filter = (b[0] >> 4) & 0x07;
    int k0, k1, i;

    if (shift > 12)
    {
        shift = 9;
    }
    if (filter > 4)
    {
        filter = 4;
    }
    k0 = filter_k0[filter];
    k1 = filter_k1[filter];
    v->block_flags = b[1];
    if (v->block_flags & 4)
    {
        v->repeat = v->addr; /* loop start */
    }
    for (i = 0; i < 28; i++)
    {
        int nib = (b[2 + i / 2] >> ((i & 1) * 4)) & 0x0F;
        int32_t s = (int16_t)(nib << 12) >> shift;
        s += (v->prev[0] * k0 + v->prev[1] * k1 + 32) >> 6;
        if (s > 32767) s = 32767;
        if (s < -32768) s = -32768;
        v->prev[1] = v->prev[0];
        v->prev[0] = (int16_t)s;
        v->block[i] = (int16_t)s;
    }
}

/* Moves to the next block once the current one is played. */
static void next_block(Voice *v)
{
    if (v->block_flags & 1)
    {
        /* loop end: jump to the repeat address; without the repeat flag the
         * voice is silenced */
        v->addr = v->repeat;
        if (!(v->block_flags & 2))
        {
            v->phase = ENV_OFF;
            v->level = 0;
        }
    }
    else
    {
        v->addr = (v->addr + 16) & (SPU_RAM_SIZE - 1);
    }
    decode_block(v);
}

/* ---- envelope -------------------------------------------------------------- */

/* One envelope step of the hardware: rate = shift and step, exponential and
 * decreasing modes as in the SPU. The decay and release registers hold the
 * shift itself (their step is fixed at -8), not shift * 4. */
static void env_step(Voice *v, int shift, int step, int exponential, int decrease)
{
    int32_t cycles = 1 << (shift > 11 ? shift - 11 : 0);
    int32_t delta = step << (shift < 11 ? 11 - shift : 0);

    if (exponential && !decrease && v->level > 0x6000)
    {
        cycles *= 4;
    }
    if (exponential && decrease)
    {
        delta = delta * v->level >> 15;
    }
    if (--v->env_counter > 0)
    {
        return;
    }
    v->env_counter = cycles;
    v->level += delta;
    if (v->level > 0x7FFF) v->level = 0x7FFF;
    if (v->level < 0) v->level = 0;
}

static void env_tick(Voice *v)
{
    uint16_t a1 = v->adsr1, a2 = v->adsr2;

    switch (v->phase)
    {
        case ENV_ATTACK:
            env_step(v, (a1 >> 10) & 0x1F, 7 - ((a1 >> 8) & 3), (a1 >> 15) & 1, 0);
            if (v->level >= 0x7FFF)
            {
                v->phase = ENV_DECAY;
                v->env_counter = 0;
            }
            break;
        case ENV_DECAY:
        {
            int32_t sustain = ((a1 & 0x0F) + 1) * 0x800;
            env_step(v, (a1 >> 4) & 0x0F, -8, 1, 1);
            if (v->level <= sustain)
            {
                v->phase = ENV_SUSTAIN;
                v->env_counter = 0;
            }
            break;
        }
        case ENV_SUSTAIN:
        {
            int decrease = (a2 >> 14) & 1;
            int step = (a2 >> 6) & 3;
            env_step(v, (a2 >> 8) & 0x1F, decrease ? -8 + step : 7 - step, (a2 >> 15) & 1, decrease);
            break;
        }
        case ENV_RELEASE:
            env_step(v, a2 & 0x1F, -8, (a2 >> 5) & 1, 1);
            if (v->level == 0)
            {
                v->phase = ENV_OFF;
            }
            break;
    }
}

/* ---- rendering ----------------------------------------------------------------- */

static int16_t clamp16(int32_t s)
{
    return (int16_t)(s > 32767 ? 32767 : s < -32768 ? -32768 : s);
}

/* Renders `frames` stereo frames at 44100 Hz (audio thread). */
void spu_render(int16_t *out, int frames)
{
    int f, i;

    lock_init();
    LOCK();
    for (f = 0; f < frames; f++)
    {
        int32_t l = 0, r = 0;

        for (i = 0; i < SPU_VOICES; i++)
        {
            Voice *v = &voices[i];
            int idx, frac;
            int32_t a, b, s;

            if (v->phase == ENV_OFF)
            {
                continue;
            }
            idx = v->counter >> 12;
            frac = v->counter & 0xFFF;
            a = idx == 0 ? v->last : v->block[idx - 1];
            b = v->block[idx];
            s = a + (((b - a) * frac) >> 12);
            env_tick(v);
            s = s * v->level >> 15;
            l += s * v->vol_l >> 14;
            r += s * v->vol_r >> 14;

            v->counter += v->pitch > 0x3FFF ? 0x3FFF : v->pitch;
            while ((v->counter >> 12) >= 28)
            {
                v->counter -= 28 << 12;
                v->last = v->block[27];
                next_block(v);
            }
        }

        /* CD input */
        if (cd_read != cd_write)
        {
            uint32_t p = cd_read % CD_RING, q = (cd_read + 1) % CD_RING;
            int32_t fr = cd_frac >> 4; /* 12-bit */
            int32_t cl = cd_ring[p][0], cr = cd_ring[p][1];
            if (cd_read + 1 != cd_write)
            {
                cl += ((cd_ring[q][0] - cl) * fr) >> 12;
                cr += ((cd_ring[q][1] - cr) * fr) >> 12;
            }
            if (!cd_mute)
            {
                l += cl * cd_vol_l >> 15;
                r += cr * cd_vol_r >> 15;
            }
            cd_frac += (cd_rate << 16) / 44100;
            cd_read += cd_frac >> 16;
            cd_frac &= 0xFFFF;
            if ((int32_t)(cd_write - cd_read) < 0)
            {
                cd_read = cd_write;
            }
        }

        out[f * 2 + 0] = clamp16(l * master_l >> 14);
        out[f * 2 + 1] = clamp16(r * master_r >> 14);
    }
    UNLOCK();
}

/* ---- voice registers ---------------------------------------------------------- */

#define VOICE(v) if ((v) < 0 || (v) >= SPU_VOICES) return; lock_init(); LOCK();

void spu_voice_set_start(int v, uint32_t addr)
{
    VOICE(v)
    voices[v].start = addr & ~15u;
    UNLOCK();
}

void spu_voice_set_pitch(int v, uint16_t pitch)
{
    VOICE(v)
    voices[v].pitch = pitch;
    UNLOCK();
}

void spu_voice_set_volume(int v, int16_t l, int16_t r)
{
    VOICE(v)
    voices[v].vol_l = l;
    voices[v].vol_r = r;
    UNLOCK();
}

void spu_voice_set_adsr(int v, uint16_t a1, uint16_t a2)
{
    VOICE(v)
    voices[v].adsr1 = a1;
    voices[v].adsr2 = a2;
    UNLOCK();
}

void spu_voice_set_reverb(int v, int on)
{
    VOICE(v)
    voices[v].reverb = on;
    UNLOCK();
}

void spu_voice_key_on(int v)
{
    Voice *p;

    VOICE(v)
    p = &voices[v];
    p->addr = p->start;
    p->repeat = p->start;
    p->counter = 0;
    p->prev[0] = p->prev[1] = 0;
    p->last = 0;
    p->level = 0;
    p->env_counter = 0;
    p->phase = ENV_ATTACK;
    decode_block(p);
    UNLOCK();
}

void spu_voice_key_off(int v)
{
    VOICE(v)
    if (voices[v].phase != ENV_OFF)
    {
        voices[v].phase = ENV_RELEASE;
        voices[v].env_counter = 0;
    }
    UNLOCK();
}

int spu_voice_active(int v)
{
    return v >= 0 && v < SPU_VOICES && voices[v].phase != ENV_OFF;
}

int spu_voice_releasing(int v)
{
    return v >= 0 && v < SPU_VOICES && (voices[v].phase == ENV_RELEASE || voices[v].phase == ENV_OFF);
}

void spu_set_master_volume(int16_t l, int16_t r)
{
    master_l = l;
    master_r = r;
}

void spu_set_reverb(int type, int16_t dl, int16_t dr)
{
    /* reverb is not emulated */
}

/* ---- CD input ----------------------------------------------------------------- */

void spu_cd_input(const int16_t *frames, int count, int rate)
{
    int i;

    lock_init();
    LOCK();
    cd_rate = (uint32_t)rate;
    /* drop the oldest audio if the ring overflows (the game paused the
     * audio thread, for example) */
    if (cd_write - cd_read + (uint32_t)count > CD_RING)
    {
        cd_read = cd_write + count - CD_RING;
    }
    for (i = 0; i < count; i++)
    {
        cd_ring[cd_write % CD_RING][0] = frames[i * 2];
        cd_ring[cd_write % CD_RING][1] = frames[i * 2 + 1];
        cd_write++;
    }
    UNLOCK();
}

void spu_cd_flush(void)
{
    lock_init();
    LOCK();
    cd_read = cd_write;
    UNLOCK();
}

void spu_set_cd_volume(int16_t l, int16_t r)
{
    cd_vol_l = l;
    cd_vol_r = r;
}

void spu_set_cd_mute(int mute)
{
    cd_mute = mute;
}

/* ---- libspu ------------------------------------------------------------------- */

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
