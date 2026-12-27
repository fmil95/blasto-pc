/*
 * libsnd.c: native libsnd over the voice interface (spu.h).
 *
 * VAB banks: the header is parsed when opened and the samples are copied
 * into sound RAM. SsVoKeyOn picks the program's tones for the note,
 * allocates voices and keys them on.
 *
 * Sequences: SEQ (one sequence) and SEP (several) files are MIDI-like
 * event streams with running status. The sequencer advances them as the
 * library does, in steps of 1/120 s and whole tenths of a tick, because the
 * music has notes that start and end within one: notes, program changes, volume (CC 7), pan
 * (CC 10), pitch bend, tempo (FF 51 and three bytes, no length; running
 * status carries over to it), and the libsnd marker (NRPN 99 = 40, then
 * CC 98 = data), which calls the game's mark callback.
 *
 * Volumes follow libsnd: bank, program and tone volumes and pans combine
 * with the note's volume into a raw SPU volume (at most 0x1555).
 */
#include <math.h>
#include <string.h>

#include "libsnd.h"
#include "psx_internal.h"
#include "spu.h"

/* ---- VAB banks ----------------------------------------------------------- */

#define MAX_VABS 16
#define MAX_VAGS 256

typedef struct
{
    int used;
    VabHdr hdr;
    ProgAtr progs[128];
    VagAtr tones[128][16]; /* by program number */
    uint32_t vag_addr[MAX_VAGS];
    uint32_t base;         /* sound RAM address of the body */
    uint32_t body_size;
    uint32_t body_done;    /* bytes transferred so far */
} Vab;

static Vab vabs[MAX_VABS];

static short open_head(unsigned char *addr, short vabid, uint32_t sbaddr, int sticky)
{
    Vab *v;
    uint8_t *p = addr;
    const uint16_t *vag_table;
    int prog, block, i;

    if (vabid < 0)
    {
        for (vabid = 0; vabid < MAX_VABS && vabs[vabid].used; vabid++)
        {
        }
    }
    if (vabid < 0 || vabid >= MAX_VABS)
    {
        return -1;
    }
    v = &vabs[vabid];
    memset(v, 0, sizeof(*v));
    memcpy(&v->hdr, p, sizeof(VabHdr));
    if (v->hdr.ps > 128)
    {
        return -1;
    }
    memcpy(v->progs, p + 0x20, sizeof(v->progs));
    /* the tone blocks belong, in order, to the programs that have tones;
     * like libsnd, record each program's block in its ProgAtr (the game
     * reads it back from the header) */
    block = 0;
    for (prog = 0; prog < 128 && block < v->hdr.ps; prog++)
    {
        if (v->progs[prog].tones == 0)
        {
            continue;
        }
        memcpy(v->tones[prog], p + 0x820 + block * 16 * 32, 16 * 32);
        *(uint32_t *)(p + 0x20 + prog * 16 + 8) = block;
        block++;
    }
    vag_table = (const uint16_t *)(p + 0x820 + v->hdr.ps * 16 * 32);
    v->body_size = 0;
    for (i = 1; i <= v->hdr.vs && i < MAX_VAGS; i++)
    {
        v->vag_addr[i] = v->body_size; /* relative until the base is known */
        v->body_size += (uint32_t)vag_table[i] << 3;
    }
    v->base = sticky ? sbaddr : spu_alloc(v->body_size);
    if (!sticky && v->base == 0 && v->body_size != 0)
    {
        return -1;
    }
    for (i = 1; i <= v->hdr.vs && i < MAX_VAGS; i++)
    {
        v->vag_addr[i] += v->base;
    }
    v->used = 1;
    return vabid;
}

short SsVabOpenHead(unsigned char *addr, short vabid)
{
    return open_head(addr, vabid, 0, 0);
}

short SsVabOpenHeadSticky(unsigned char *addr, short vabid, unsigned long sbaddr)
{
    return open_head(addr, vabid, sbaddr, 1);
}

short SsVabTransBody(unsigned char *addr, short vabid)
{
    Vab *v;

    if (vabid < 0 || vabid >= MAX_VABS || !vabs[vabid].used)
    {
        return -1;
    }
    v = &vabs[vabid];
    spu_upload(v->base, addr, v->body_size);
    v->body_done = v->body_size;
    return vabid;
}

/* Returns -2 while more data is expected, the VAB id once complete. */
short SsVabTransBodyPartly(unsigned char *addr, unsigned long bufsize, short vabid)
{
    Vab *v;
    uint32_t n;

    if (vabid < 0 || vabid >= MAX_VABS || !vabs[vabid].used)
    {
        return -1;
    }
    v = &vabs[vabid];
    n = v->body_size - v->body_done;
    if (n > bufsize)
    {
        n = (uint32_t)bufsize;
    }
    spu_upload(v->base + v->body_done, addr, n);
    v->body_done += n;
    return v->body_done >= v->body_size ? vabid : -2;
}

short SsVabTransCompleted(short immediateFlag)
{
    return 1; /* uploads are synchronous */
}

void SsVabClose(short vabid)
{
    if (vabid >= 0 && vabid < MAX_VABS && vabs[vabid].used)
    {
        spu_free(vabs[vabid].base); /* ignored for sticky banks */
        vabs[vabid].used = 0;
    }
}

/* ---- volumes and pitch ------------------------------------------------------- */

static void pan_scale(int pan, int32_t *l, int32_t *r)
{
    if (pan < 64)
    {
        *r = *r * pan / 63;
    }
    else
    {
        *l = *l * (127 - pan) / 63;
    }
}

/* SPU volume of a tone played at volume `v` (0..127) and pan `pan`, before
 * the sequence volume, as libsnd's _SsVmKeyOnNow works it out: the VAB,
 * program and tone volumes scale 0x3FFF, then the tone, program and note
 * pans (the VAB header's pan is not used). */
static void tone_volume(const Vab *vab, int prog, const VagAtr *t, int v, int pan, int32_t *lp, int32_t *rp)
{
    int32_t mix = v * (vab->hdr.mvol * 0x3FFF) / 16129;
    int32_t l, r;

    mix = mix * vab->progs[prog].mvol * t->vol / 16129;
    l = r = mix;
    pan_scale(t->pan, &l, &r);
    pan_scale(vab->progs[prog].mpan, &l, &r);
    pan_scale(pan, &l, &r);
    *lp = l;
    *rp = r;
}

/* A sequence's notes: the sequence volume, then the square of the result
 * (libsnd's volume curve; sound effects, SsVoKeyOn, play without either). */
static int16_t seq_volume(int32_t base, int seq)
{
    int32_t v = base * seq / 127;

    return (int16_t)(v * v / 0x3FFF);
}

/* SsVoKeyOn's left/right volumes as a volume and a pan, as libsnd does. */
static void lr_to_volpan(int vl, int vr, int *vol, int *pan)
{
    if (vr < vl)
    {
        *vol = vl;
        *pan = (vr << 6) / (vl ? vl : 1);
    }
    else
    {
        *vol = vr;
        *pan = 127 - vl * 63 / (vr ? vr : 1);
    }
}

/* libsnd's pitch table: 0x1000 * 2^((semitone + k/16) / 12), as the game's
 * copy has it (12 semitones, 16 steps each). */
static const uint16_t pitch_table[192] = {
    0x1000, 0x100E, 0x101D, 0x102C, 0x103B, 0x104A, 0x1059, 0x1068, 0x1078, 0x1087, 0x1096, 0x10A5, 0x10B5, 0x10C4, 0x10D4, 0x10E3,
    0x10F3, 0x1103, 0x1113, 0x1122, 0x1132, 0x1142, 0x1152, 0x1162, 0x1172, 0x1182, 0x1193, 0x11A3, 0x11B3, 0x11C4, 0x11D4, 0x11E5,
    0x11F5, 0x1206, 0x1216, 0x1227, 0x1238, 0x1249, 0x125A, 0x126B, 0x127C, 0x128D, 0x129E, 0x12AF, 0x12C1, 0x12D2, 0x12E3, 0x12F5,
    0x1306, 0x1318, 0x132A, 0x133C, 0x134D, 0x135F, 0x1371, 0x1383, 0x1395, 0x13A7, 0x13BA, 0x13CC, 0x13DE, 0x13F1, 0x1403, 0x1416,
    0x1428, 0x143B, 0x144E, 0x1460, 0x1473, 0x1486, 0x1499, 0x14AC, 0x14BF, 0x14D3, 0x14E6, 0x14F9, 0x150D, 0x1520, 0x1534, 0x1547,
    0x155B, 0x156F, 0x1583, 0x1597, 0x15AB, 0x15BF, 0x15D3, 0x15E7, 0x15FB, 0x1610, 0x1624, 0x1638, 0x164D, 0x1662, 0x1676, 0x168B,
    0x16A0, 0x16B5, 0x16CA, 0x16DF, 0x16F4, 0x170A, 0x171F, 0x1734, 0x174A, 0x175F, 0x1775, 0x178B, 0x17A1, 0x17B6, 0x17CC, 0x17E2,
    0x17F9, 0x180F, 0x1825, 0x183B, 0x1852, 0x1868, 0x187F, 0x1896, 0x18AC, 0x18C3, 0x18DA, 0x18F1, 0x1908, 0x191F, 0x1937, 0x194E,
    0x1965, 0x197D, 0x1995, 0x19AC, 0x19C4, 0x19DC, 0x19F4, 0x1A0C, 0x1A24, 0x1A3C, 0x1A55, 0x1A6D, 0x1A85, 0x1A9E, 0x1AB7, 0x1ACF,
    0x1AE8, 0x1B01, 0x1B1A, 0x1B33, 0x1B4C, 0x1B66, 0x1B7F, 0x1B98, 0x1BB2, 0x1BCC, 0x1BE5, 0x1BFF, 0x1C19, 0x1C33, 0x1C4D, 0x1C67,
    0x1C82, 0x1C9C, 0x1CB7, 0x1CD1, 0x1CEC, 0x1D07, 0x1D22, 0x1D3D, 0x1D58, 0x1D73, 0x1D8E, 0x1DA9, 0x1DC5, 0x1DE0, 0x1DFC, 0x1E18,
    0x1E34, 0x1E50, 0x1E6C, 0x1E88, 0x1EA4, 0x1EC1, 0x1EDD, 0x1EFA, 0x1F16, 0x1F33, 0x1F50, 0x1F6D, 0x1F8A, 0x1FA7, 0x1FC5, 0x1FE2,
};

/* From the table: a note `d` semitones over 0x1000 / 32, and `k` 16ths. */
static uint32_t table_pitch(int d, int k)
{
    int oct;

    if (d < 0)
    {
        d = 0;
    }
    oct = d / 12;
    k += (d - oct * 12) * 16;
    if (k < 0)
    {
        k += 192;
        oct--;
    }
    if (k > 191)
    {
        k -= 192;
        oct++;
    }
    return oct >= 5 ? (uint32_t)pitch_table[k] << (oct - 5) : pitch_table[k] >> (5 - oct);
}

/* libsnd's note2pitch: the note against the tone's centre, plus its fine
 * tune `shift` (a signed byte, in 128ths of a semitone, used in 16ths).
 * The fine tune raises the pitch. SsVoKeyOn's fine pitch scales the result. */
static uint16_t tone_pitch(const VagAtr *t, int note, int fine)
{
    int fine_tune = (signed char)t->shift;
    uint32_t pitch;

    if (fine_tune < 0)
    {
        fine_tune += 7;
    }
    pitch = table_pitch(note - t->center + 60, fine_tune >> 3 > 15 ? 15 : fine_tune >> 3);
    if (fine != 0)
    {
        pitch = (uint32_t)(pitch * pow(2.0, fine / 128.0 / 12.0));
    }
    return (uint16_t)(pitch > 0x3FFF ? 0x3FFF : pitch);
}

/* A note bent by `bend`, -64..63, as _SsVmPBVoice has it. */
static uint16_t bent_pitch(const VagAtr *t, int note, int bend)
{
    int fine = 0, by;
    uint32_t pitch;

    if (bend > 0)
    {
        by = bend * t->pbmax;
        note += by / 63;
        fine = by % 63 * 2;
    }
    else if (bend < 0)
    {
        by = bend * t->pbmin;
        note += (by >> 6) - 1;
        fine = (by & 63) * 2 + 127;
    }
    fine = (fine + (unsigned char)t->shift) / 8;
    pitch = table_pitch(note - t->center + 60 + fine / 16, fine % 16);
    return (uint16_t)(pitch > 0x3FFF ? 0x3FFF : pitch);
}

/* ---- voices ------------------------------------------------------------------- */

#define OWNER_NONE  -2
#define OWNER_VOKEY -1 /* SsVoKeyOn; else a sequence: access * 32 + seq */

/* Who used the voice last; it stays after the voice is keyed off, as in libsnd */
typedef struct
{
    int owner;
    int on;       /* neither keyed off nor silent for a while */
    int silent;   /* steps without a sound */
    int priority; /* the tone's */
    int age;      /* voices used since */
    int vab, prog, tone;
    int note, fine;
    int32_t base_l, base_r; /* before the sequence volume */
} VoiceUse;

static VoiceUse voice_use[SPU_VOICES];

/* libsnd's _SsVmAlloc: a free voice, else the quietest of those with the lowest priority, the
 * oldest of them if several are; none if all have a higher one than the new note. */
static int alloc_voice(int priority)
{
    int i, best = -1, level = 0xFFFF, age = 0;

    for (i = 0; i < SPU_VOICES; i++)
    {
        VoiceUse *u = &voice_use[i];
        int now = spu_voice_level(i);

        if (!u->on && now == 0)
        {
            best = i;
            break;
        }
        if (u->priority < priority || (u->priority == priority && (now < level || (now == level && u->age > age))))
        {
            best = i;
            priority = u->priority;
            level = now;
            age = u->age;
        }
    }
    if (best >= 0)
    {
        for (i = 0; i < SPU_VOICES; i++)
        {
            voice_use[i].age++;
        }
        voice_use[best].age = 0;
    }
    return best;
}

/* Each step: what ended by itself is free again, as in _SsVmFlush. */
static void free_voices(void)
{
    int i;

    for (i = 0; i < SPU_VOICES; i++)
    {
        VoiceUse *u = &voice_use[i];

        u->silent = spu_voice_level(i) == 0 ? u->silent + 1 : 0;
        if (u->silent >= 15)
        {
            u->on = 0;
        }
    }
}

static void voice_off(int voice)
{
    voice_use[voice].on = 0;
    spu_voice_key_off(voice);
}

/* Keys on every tone of the program that covers `note`; returns the voices. */
static long key_on(int owner, int vabid, int prog, int note, int fine, int vol, int pan, int seq_l, int seq_r)
{
    Vab *v;
    long mask = 0;
    int t;

    if (vabid < 0 || vabid >= MAX_VABS || !vabs[vabid].used || prog < 0 || prog > 127)
    {
        return 0;
    }
    v = &vabs[vabid];
    for (t = 0; t < v->progs[prog].tones && t < 16; t++)
    {
        const VagAtr *tone = &v->tones[prog][t];
        int32_t l, r;
        int voice;

        if (note < tone->min || note > tone->max || tone->vag <= 0 || tone->vag >= MAX_VAGS)
        {
            continue;
        }
        voice = alloc_voice(tone->prior);
        if (voice < 0)
        {
            continue;
        }
        tone_volume(v, prog, tone, vol, pan, &l, &r);
        voice_use[voice].owner = owner;
        voice_use[voice].on = 1;
        voice_use[voice].silent = 0;
        voice_use[voice].priority = tone->prior;
        voice_use[voice].vab = vabid;
        voice_use[voice].prog = prog;
        voice_use[voice].tone = t;
        voice_use[voice].note = note;
        voice_use[voice].fine = fine;
        voice_use[voice].base_l = l;
        voice_use[voice].base_r = r;
        spu_voice_set_start(voice, v->vag_addr[tone->vag]);
        spu_voice_set_pitch(voice, tone_pitch(tone, note, fine));
        spu_voice_set_adsr(voice, tone->adsr1, tone->adsr2);
        spu_voice_set_reverb(voice, (tone->mode & 4) != 0);
        if (owner == OWNER_VOKEY)
        {
            spu_voice_set_volume(voice, (int16_t)l, (int16_t)r);
        }
        else
        {
            spu_voice_set_volume(voice, seq_volume(l, seq_l), seq_volume(r, seq_r));
        }
        spu_voice_key_on(voice);
        mask |= 1L << voice;
    }
    return mask;
}

/* vab_pro: VAB id << 8 | program; pitch: note << 8 | fine. Returns the
 * voices used, as a bit mask. */
long SsVoKeyOn(long vab_pro, long pitch, unsigned short volL, unsigned short volR)
{
    int vol, pan;

    lr_to_volpan(volL, volR, &vol, &pan);
    return key_on(OWNER_VOKEY, (vab_pro >> 8) & 0xFF, vab_pro & 0x7F, (pitch >> 8) & 0x7F, pitch & 0xFF, vol, pan,
                  127, 127);
}

long SsVoKeyOff(long vab_pro, long pitch)
{
    int vabid = (vab_pro >> 8) & 0xFF, prog = vab_pro & 0x7F;
    int note = (pitch >> 8) & 0x7F;
    int i;

    for (i = 0; i < SPU_VOICES; i++)
    {
        VoiceUse *u = &voice_use[i];
        if (u->owner == OWNER_VOKEY && u->vab == vabid && u->prog == prog && u->note == note)
        {
            voice_off(i);
        }
    }
    return 0;
}

void SsUtAllKeyOff(short mode)
{
    int i;

    for (i = 0; i < SPU_VOICES; i++)
    {
        voice_off(i);
        voice_use[i].owner = OWNER_NONE;
    }
}

short SsUtChangePitch(short voice, short vabId, short prog, short old_note, short old_fine, short new_note,
                      short new_fine)
{
    const VagAtr *tone;

    if (voice < 0 || voice >= SPU_VOICES || vabId < 0 || vabId >= MAX_VABS || !vabs[vabId].used)
    {
        return -1;
    }
    tone = &vabs[vabId].tones[prog & 0x7F][voice_use[voice].tone];
    /* The voice keeps the note it was keyed on with: SsVoKeyOff is asked for
     * that one (and the game passes it as old_note on every change). */
    spu_voice_set_pitch(voice, tone_pitch(tone, new_note, new_fine));
    return 0;
}

/* Raw SPU volumes, as the game computes them. */
short SsUtSetDetVVol(short voice, short detvoll, short detvolr)
{
    if (voice < 0 || voice >= SPU_VOICES)
    {
        return -1;
    }
    spu_voice_set_volume(voice, detvoll, detvolr);
    return 0;
}

/* ---- system --------------------------------------------------------------------- */

static int reverb_type;
static int16_t reverb_l, reverb_r;
static int tick_rate = 60;
static int cd_mix = 1;
static int16_t cd_l = 127, cd_r = 127;

static void update_cd_volume(void)
{
    spu_set_cd_mute(!cd_mix);
    spu_set_cd_volume((int16_t)(cd_l * 0x7FFF / 127), (int16_t)(cd_r * 0x7FFF / 127));
}

void SsInit(void)
{
    int i;

    spu_init();
    memset(vabs, 0, sizeof(vabs));
    for (i = 0; i < SPU_VOICES; i++)
    {
        voice_use[i].owner = OWNER_NONE;
    }
    update_cd_volume();
}

void SsQuit(void)
{
    SsUtAllKeyOff(0);
}

void SsStart(void)
{
}

void SsStart2(void)
{
}

void SsEnd(void)
{
}

void SsSetTableSize(char *table, short s_max, short t_max)
{
}

void SsSetTickMode(long tick_mode)
{
    static const int rates[] = {60, 60, 240, 120, 50, 60};
    tick_rate = rates[(tick_mode & 0xFFF) < 6 ? (tick_mode & 0xFFF) : 0];
}

void SsSetMono(void)
{
}

void SsSetStereo(void)
{
}

void SsSetMVol(short voll, short volr)
{
    spu_set_master_volume((int16_t)(voll * 0x3FFF / 127), (int16_t)(volr * 0x3FFF / 127));
}

/* Serial input A is the CD. attr SS_MIX: mixed in or not. */
void SsSetSerialAttr(char s_num, char attr, char mode)
{
    if (s_num == SS_SERIAL_A && attr == SS_MIX)
    {
        cd_mix = mode == SS_SON;
        update_cd_volume();
    }
}

void SsSetSerialVol(char s_num, short voll, short volr)
{
    if (s_num == SS_SERIAL_A)
    {
        cd_l = voll;
        cd_r = volr;
        update_cd_volume();
    }
}

void SsSeqCalledTbyT(void)
{
}

void SsUtReverbOn(void)
{
    spu_set_reverb_enable(1);
}

void SsUtReverbOff(void)
{
    spu_set_reverb_enable(0);
}

short SsUtSetReverbType(short type)
{
    if (type < 0 || type > 9)
    {
        return -1;
    }
    if (type != reverb_type)
    {
        psx_log("snd: reverb mode %d\n", type);
    }
    reverb_type = type;
    spu_set_reverb_mode(type);
    return type;
}

/* depth 0..127; libsnd scales it to the SPU's 0..0x7FFF at once */
void SsUtSetReverbDepth(short ldepth, short rdepth)
{
    reverb_l = (int16_t)(ldepth * 0x7FFF / 127);
    reverb_r = (int16_t)(rdepth * 0x7FFF / 127);
    if (ldepth != 0 || rdepth != 0)
    {
        psx_log("snd: reverb depth %d/%d\n", ldepth, rdepth);
    }
    spu_set_reverb_depth(reverb_l, reverb_r);
}

/* ---- sequencer ------------------------------------------------------------------- */

#define MAX_ACCESS 16
#define MAX_TRACKS 32

typedef struct
{
    const uint8_t *data;  /* first event */
    const uint8_t *pos;
    int resolution;       /* ticks per quarter note */
    int wait0, wait;      /* until the next event, in tenths of a tick */
    int step0, step;      /* what a step of the sequencer takes off it */
    int running;
    int playing, paused, ended;
    int loops, played;    /* times to play; 0 = forever */
    int program[16], volume[16], pan[16];
    int nrpn;
    long muted;
    int vol_l, vol_r;     /* 0..127 */
    double cresc_step, cresc_left, cresc_vol;
    SsMarkCallbackProc mark;
} Track;

typedef struct
{
    int used;
    int vab;
    int ntracks;
    Track tracks[MAX_TRACKS];
} Access;

static Access access_table[MAX_ACCESS];

static Track *track(short n, short s)
{
    if (n < 0 || n >= MAX_ACCESS || !access_table[n].used || s < 0 || s >= access_table[n].ntracks)
    {
        return NULL;
    }
    return &access_table[n].tracks[s];
}

static uint32_t vlq(const uint8_t **p)
{
    uint32_t v = 0;
    uint8_t c;

    do
    {
        c = *(*p)++;
        v = (v << 7) | (c & 0x7F);
    } while (c & 0x80);
    return v;
}

/* A step in tenths of a tick, for a tempo in beats per minute: rounded, so the music's speed is
 * a little off what is written, as on the console. */
static int step_length(const Track *t, int bpm)
{
    int ticks = t->resolution * bpm * 10, steps = tick_rate * 60;
    int step = ticks / steps + (ticks % steps > steps / 2);

    return step > 0 ? step : 1;
}

/* What libsnd sets when it opens a sequence, and again when it stops one; not when it repeats. */
static void track_reset(Track *t)
{
    int c;

    t->pos = t->data;
    t->wait = t->wait0;
    t->step = t->step0;
    t->running = 0;
    t->nrpn = -1;
    for (c = 0; c < 16; c++)
    {
        t->program[c] = c;
        t->volume[c] = 127;
        t->pan[c] = 64;
    }
}

static void track_init(Track *t, const uint8_t *data, int resolution, uint32_t tempo)
{
    memset(t, 0, sizeof(*t));
    t->resolution = resolution ? resolution : 480;
    t->step0 = step_length(t, tempo ? (int)((60000000 + tempo / 2) / tempo) : 120);
    t->wait0 = (int)vlq(&data) * 10;
    t->data = data;
    t->vol_l = t->vol_r = 127;
    track_reset(t);
}

static void track_voices_off(int owner)
{
    int i;

    for (i = 0; i < SPU_VOICES; i++)
    {
        if (voice_use[i].owner == owner)
        {
            voice_off(i);
        }
    }
}

static void track_apply_volume(int owner, const Track *t)
{
    int i;

    for (i = 0; i < SPU_VOICES; i++)
    {
        if (voice_use[i].owner == owner)
        {
            spu_voice_set_volume(i, seq_volume(voice_use[i].base_l, t->vol_l),
                                 seq_volume(voice_use[i].base_r, t->vol_r));
        }
    }
}

/* Runs one event and reads the time to the next, as _SsGetSeqData. */
static void track_event(short n, short s, Track *t, int owner, int vab)
{
    int status = *t->pos++;
    int c, a, i;

    if (status & 0x80)
    {
        t->running = status;
        a = *t->pos++;
    }
    else
    {
        a = status;
        status = t->running;
    }
    c = status & 0x0F;
    switch (status & 0xF0)
    {
        case 0x90:
            i = *t->pos++;
            t->wait = (int)vlq(&t->pos) * 10;
            if (i == 0)
            {
                /* the note of that instrument on any channel */
                for (i = 0; i < SPU_VOICES; i++)
                {
                    VoiceUse *u = &voice_use[i];
                    if (u->owner == owner && u->vab == vab && u->prog == t->program[c] && u->note == a)
                    {
                        voice_off(i);
                    }
                }
            }
            else if (!(t->muted & (1L << c)))
            {
                key_on(owner, vab, t->program[c], a, 0, i * t->volume[c] / 127, t->pan[c], t->vol_l, t->vol_r);
            }
            return;
        case 0xB0:
            i = *t->pos++;
            switch (a)
            {
                case 7:
                    t->volume[c] = i;
                    break;
                case 10:
                    t->pan[c] = i;
                    break;
                case 99: /* NRPN MSB */
                    t->nrpn = i;
                    break;
                case 98: /* NRPN LSB: with 40, the marker */
                    if (t->nrpn == 40 && t->mark != NULL)
                    {
                        /* If it stops the sequence, that is back at its first event by now, and
                         * libsnd takes the start of that for the time to the next: some 8000
                         * ticks. So a "go on with that piece" ends the markers of this moment:
                         * the music has "if calm, go to 7; go to 2". */
                        t->mark(n, s, (short)i);
                    }
                    break;
            }
            break;
        case 0xC0:
            t->program[c] = a;
            break;
        case 0xE0:
            a = *t->pos++ - 64; /* the low 7 bits are not used */
            for (i = 0; i < SPU_VOICES; i++)
            {
                VoiceUse *u = &voice_use[i];
                if (u->owner == owner && u->vab == vab && u->prog == t->program[c])
                {
                    spu_voice_set_pitch(i, bent_pitch(&vabs[vab].tones[u->prog][u->tone], u->note, a));
                }
            }
            break;
        case 0xF0:
            /* no length byte: FF 2F ends the track, FF 51 is followed by the tempo's three bytes */
            if (a == 0x2F)
            {
                t->pos = t->data;
                t->wait = 0;
                if (t->loops != 0 && ++t->played >= t->loops)
                {
                    track_voices_off(owner);
                    track_reset(t);
                    t->ended = 1;
                    t->playing = 0;
                }
                return;
            }
            if (a == 0x51)
            {
                uint32_t tempo = (t->pos[0] << 16) | (t->pos[1] << 8) | t->pos[2];

                t->pos += 3;
                t->step = step_length(t, tempo ? (int)(60000000 / tempo) : 120);
            }
            break;
        default:
            return; /* data with no event before it: libsnd skips the byte */
    }
    t->wait = (int)vlq(&t->pos) * 10;
}

/* A step of the sequencer, as _SsSeqPlay. */
static void track_step(short n, short s)
{
    Access *acc = &access_table[n];
    Track *t = &acc->tracks[s];
    int owner = n * MAX_TRACKS + s;
    int guard = 0, time;

    if (t->cresc_left > 0)
    {
        double part = 1.0 / tick_rate < t->cresc_left ? 1.0 / tick_rate : t->cresc_left;
        t->cresc_vol += t->cresc_step * part;
        t->cresc_left -= part;
        t->vol_l = t->vol_r = (int)(t->cresc_vol < 0 ? 0 : t->cresc_vol > 127 ? 127 : t->cresc_vol);
        track_apply_volume(owner, t);
    }
    if (!t->playing || t->paused)
    {
        return;
    }
    if (t->wait > t->step)
    {
        t->wait -= t->step;
        return;
    }
    time = t->wait;
    do
    {
        do
        {
            track_event(n, s, t, owner, acc->vab);
        } while (t->wait == 0 && t->playing && guard++ < 10000);
        time += t->wait;
    } while (time < t->step && t->playing && guard++ < 10000);
    if (t->playing)
    {
        t->wait = time - t->step;
    }
    else
    {
        track_reset(t);
    }
}

/* Hardware thread, each vertical blank: the steps of the time since the last. */
void psx_snd_vblank(void)
{
    static double last, due;
    double now = psx_time();
    short n, s;

    due += (now - last) * tick_rate;
    last = now;
    if (due > tick_rate / 10) /* the game was held up */
    {
        due = 2;
    }
    for (; due >= 1; due -= 1)
    {
        spu_step_begin(44100.0 / tick_rate);
        free_voices();
        for (n = 0; n < MAX_ACCESS; n++)
        {
            for (s = 0; access_table[n].used && s < access_table[n].ntracks; s++)
            {
                track_step(n, s);
            }
        }
        spu_step_end();
    }
}

static short open_access(int vab)
{
    short i;

    for (i = 0; i < MAX_ACCESS; i++)
    {
        if (!access_table[i].used)
        {
            memset(&access_table[i], 0, sizeof(access_table[i]));
            access_table[i].used = 1;
            access_table[i].vab = vab;
            return i;
        }
    }
    return -1;
}

static uint32_t be(const uint8_t *p, int n)
{
    uint32_t v = 0;

    while (n-- > 0)
    {
        v = (v << 8) | *p++;
    }
    return v;
}

/* SEQ: "pQES", version (4), resolution (2), tempo (3), rhythm (2), events */
short SsSeqOpen(unsigned long *addr, short vab_id)
{
    const uint8_t *p = (const uint8_t *)addr;
    short n = open_access(vab_id);

    if (n < 0)
    {
        return -1;
    }
    access_table[n].ntracks = 1;
    track_init(&access_table[n].tracks[0], p + 15, be(p + 8, 2), be(p + 10, 3));
    return n;
}

/* SEP: "pQES", version (2), then per sequence: id (2), resolution (2),
 * tempo (3), rhythm (2), size (4), events */
short SsSepOpen(unsigned long *addr, short vab_id, short seq_num)
{
    const uint8_t *p = (const uint8_t *)addr + 6;
    short n = open_access(vab_id);
    int s;

    if (n < 0)
    {
        return -1;
    }
    if (seq_num > MAX_TRACKS)
    {
        seq_num = MAX_TRACKS;
    }
    access_table[n].ntracks = seq_num;
    psx_log("snd: SEP %d opened, %d sequences, vab %d\n", n, seq_num, vab_id);
    for (s = 0; s < seq_num; s++)
    {
        uint32_t size = be(p + 9, 4);
        track_init(&access_table[n].tracks[s], p + 13, be(p + 2, 2), be(p + 4, 3));
        p += 13 + size;
    }
    return n;
}

void SsSepClose(short n)
{
    int s;

    if (n < 0 || n >= MAX_ACCESS || !access_table[n].used)
    {
        return;
    }
    for (s = 0; s < access_table[n].ntracks; s++)
    {
        track_voices_off(n * MAX_TRACKS + s);
    }
    access_table[n].used = 0;
}

void SsSeqClose(short n)
{
    SsSepClose(n);
}

void SsSepPlay(short n, short s, char play_mode, short l_count)
{
    Track *t = track(n, s);

    if (t == NULL)
    {
        return;
    }
    psx_log("snd: play %d/%d loops %d at vblank %u, volume %d/%d\n", n, s, l_count, (unsigned)psx_vblank_count, t->vol_l, t->vol_r);
    t->pos = t->data;
    t->loops = l_count;
    t->played = 0;
    t->ended = 0;
    t->playing = 1;
    t->paused = play_mode == SSPLAY_PAUSE;
}

void SsSepPause(short n, short s)
{
    Track *t = track(n, s);

    if (t != NULL && t->playing)
    {
        t->paused = 1;
        track_voices_off(n * MAX_TRACKS + s);
    }
}

void SsSepReplay(short n, short s)
{
    Track *t = track(n, s);

    if (t != NULL)
    {
        t->paused = 0;
    }
}

void SsSepStop(short n, short s)
{
    Track *t = track(n, s);

    if (t != NULL)
    {
        t->playing = 0;
        t->paused = 0;
        track_voices_off(n * MAX_TRACKS + s);
        track_reset(t);
    }
}

void SsSepSetVol(short n, short s, short voll, short volr)
{
    Track *t = track(n, s);

    if (t != NULL)
    {
        t->vol_l = voll & 0x7F;
        t->vol_r = volr & 0x7F;
        t->cresc_left = 0;
        track_apply_volume(n * MAX_TRACKS + s, t);
    }
}

/* Changes the volume by `vol` over `v_time` sequencer ticks. */
void SsSepSetCrescendo(short n, short s, short vol, long v_time)
{
    Track *t = track(n, s);

    if (t == NULL)
    {
        return;
    }
    t->cresc_vol = (t->vol_l + t->vol_r) / 2.0;
    if (v_time <= 0)
    {
        t->cresc_vol += vol;
        t->cresc_left = 1e-9;
        t->cresc_step = 0;
        return;
    }
    t->cresc_left = (double)v_time / tick_rate;
    t->cresc_step = vol / t->cresc_left;
}

short SsIsEos(short n, short s)
{
    Track *t = track(n, s);

    return t != NULL && t->playing && !t->ended;
}

void SsSetMarkCallback(short n, short s, SsMarkCallbackProc proc)
{
    Track *t = track(n, s);

    if (t != NULL)
    {
        t->mark = proc;
    }
}

/* The notes that sound go on to their end. */
void SsChannelMute(short n, short s, long channels)
{
    Track *t = track(n, s);

    if (t != NULL)
    {
        t->muted = channels;
    }
}

void SsSeqPlay(short n, char play_mode, short l_count)
{
    SsSepPlay(n, 0, play_mode, l_count);
}

void SsSeqPause(short n)
{
    SsSepPause(n, 0);
}

void SsSeqReplay(short n)
{
    SsSepReplay(n, 0);
}

void SsSeqStop(short n)
{
    SsSepStop(n, 0);
}

void SsSeqSetVol(short n, short voll, short volr)
{
    SsSepSetVol(n, 0, voll, volr);
}

void SsSeqSetCrescendo(short n, short vol, long v_time)
{
    SsSepSetCrescendo(n, 0, vol, v_time);
}

/* The game switches executables: on the PS1 each one carries its own libsnd,
 * so the next starts with no sequences or banks open. Here the library stays,
 * and the sequences left open point into the overlay being unloaded. */
void psx_snd_reset(void)
{
    int i;

    SsUtAllKeyOff(0);
    memset(access_table, 0, sizeof(access_table));
    memset(vabs, 0, sizeof(vabs));
    for (i = 0; i < SPU_VOICES; i++)
    {
        voice_use[i].owner = OWNER_NONE;
    }
}
