/*
 * libsnd.c: native libsnd over the voice interface (spu.h).
 *
 * VAB banks: the header is parsed when opened and the samples are copied
 * into sound RAM; SsVoKeyOn picks the program's tones for the note,
 * allocates voices and keys them on.
 *
 * Sequences (SEQ/SEP): opening, volume and state calls are accepted and
 * tracked, but the MIDI sequencer itself is not written yet, so music is
 * silent and a playing sequence never reaches its end.
 */
#include <math.h>
#include <string.h>

#include "libsnd.h"
#include "psx_internal.h"
#include "spu.h"

/* ---- VAB banks ----------------------------------------------------------- */

#define MAX_VABS  16
#define MAX_VAGS  256

typedef struct
{
    int used;
    VabHdr hdr;
    ProgAtr progs[128];
    VagAtr tones[128][16]; /* by program number */
    uint32_t vag_addr[MAX_VAGS];
    uint32_t vag_size[MAX_VAGS];
    uint32_t base;          /* sound RAM address of the body */
    uint32_t body_size;
    uint32_t body_done;     /* bytes transferred so far */
} Vab;

static Vab vabs[MAX_VABS];
static short last_transfer = -1;

static short open_head(unsigned char *addr, short vabid, uint32_t sbaddr, int sticky)
{
    Vab *v;
    const uint8_t *p = addr;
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
    /* the tone blocks belong, in order, to the programs that have tones */
    block = 0;
    for (prog = 0; prog < 128 && block < v->hdr.ps; prog++)
    {
        if (v->progs[prog].tones == 0)
        {
            continue;
        }
        memcpy(v->tones[prog], p + 0x820 + block * 16 * 32, 16 * 32);
        block++;
    }
    vag_table = (const uint16_t *)(p + 0x820 + v->hdr.ps * 16 * 32);
    v->body_size = 0;
    for (i = 1; i <= v->hdr.vs && i < MAX_VAGS; i++)
    {
        v->vag_size[i] = (uint32_t)vag_table[i] << 3;
        v->vag_addr[i] = v->body_size; /* relative until the base is known */
        v->body_size += v->vag_size[i];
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
    last_transfer = vabid;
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
    last_transfer = vabid;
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
        /* sticky banks own no allocation; spu_free ignores unknown addresses */
        spu_free(vabs[vabid].base);
        vabs[vabid].used = 0;
    }
}

/* ---- voices ------------------------------------------------------------------- */

typedef struct
{
    int vab, prog, tone;
    int note, fine;
} VoiceUse;

static VoiceUse voice_use[SPU_VOICES];
static int voice_age[SPU_VOICES], age_clock;
static int16_t mvol_l = 127, mvol_r = 127;

static uint16_t note_pitch(const VagAtr *t, int note, int fine)
{
    double semis = (note - t->center) + (fine - t->shift) / 128.0;
    double pitch = 4096.0 * pow(2.0, semis / 12.0);

    if (pitch > 0x3FFF)
    {
        pitch = 0x3FFF;
    }
    return (uint16_t)pitch;
}

static void voice_volume(int voice, const Vab *v, const ProgAtr *p, const VagAtr *t, int vl, int vr)
{
    /* volume products are 7-bit fractions; pan 64 is centre */
    long base = (long)v->hdr.mvol * p->mvol * t->vol;
    long l = base * vl / (127L * 127 * 127) * 0x3FFF / 127;
    long r = base * vr / (127L * 127 * 127) * 0x3FFF / 127;
    int pan = t->pan;

    if (pan < 64)
    {
        r = r * pan / 64;
    }
    else if (pan > 64)
    {
        l = l * (127 - pan) / 63;
    }
    spu_voice_set_volume(voice, (int16_t)l, (int16_t)r);
}

static int alloc_voice(void)
{
    int i, best = 0;

    for (i = 0; i < SPU_VOICES; i++)
    {
        if (!spu_voice_active(i))
        {
            return i;
        }
        if (voice_age[i] < voice_age[best])
        {
            best = i;
        }
    }
    spu_voice_key_off(best);
    return best;
}

/* vab_pro: VAB id << 8 | program; pitch: note << 8 | fine. Returns the
 * voices used, as a bit mask. */
long SsVoKeyOn(long vab_pro, long pitch, unsigned short volL, unsigned short volR)
{
    int vabid = (vab_pro >> 8) & 0xFF, prog = vab_pro & 0x7F;
    int note = (pitch >> 8) & 0x7F, fine = pitch & 0xFF;
    Vab *v;
    long mask = 0;
    int t;

    if (vabid >= MAX_VABS || !vabs[vabid].used)
    {
        return 0;
    }
    v = &vabs[vabid];
    for (t = 0; t < v->progs[prog].tones && t < 16; t++)
    {
        const VagAtr *tone = &v->tones[prog][t];
        int voice;

        if (note < tone->min || note > tone->max || tone->vag <= 0 || tone->vag >= MAX_VAGS)
        {
            continue;
        }
        voice = alloc_voice();
        voice_use[voice].vab = vabid;
        voice_use[voice].prog = prog;
        voice_use[voice].tone = t;
        voice_use[voice].note = note;
        voice_use[voice].fine = fine;
        voice_age[voice] = ++age_clock;
        spu_voice_set_start(voice, v->vag_addr[tone->vag]);
        spu_voice_set_pitch(voice, note_pitch(tone, note, fine));
        spu_voice_set_adsr(voice, tone->adsr1, tone->adsr2);
        spu_voice_set_reverb(voice, (tone->mode & 4) != 0);
        voice_volume(voice, v, &v->progs[prog], tone, volL, volR);
        spu_voice_key_on(voice);
        mask |= 1L << voice;
    }
    return mask;
}

long SsVoKeyOff(long vab_pro, long pitch)
{
    int vabid = (vab_pro >> 8) & 0xFF, prog = vab_pro & 0x7F;
    int note = (pitch >> 8) & 0x7F;
    int i;

    for (i = 0; i < SPU_VOICES; i++)
    {
        if (spu_voice_active(i) && voice_use[i].vab == vabid && voice_use[i].prog == prog &&
            voice_use[i].note == note)
        {
            spu_voice_key_off(i);
        }
    }
    return 0;
}

void SsUtAllKeyOff(short mode)
{
    int i;

    for (i = 0; i < SPU_VOICES; i++)
    {
        spu_voice_key_off(i);
    }
}

short SsUtChangePitch(short voice, short vabId, short prog, short old_note, short old_fine, short new_note,
                      short new_fine)
{
    Vab *v;
    const VagAtr *tone;

    if (voice < 0 || voice >= SPU_VOICES || vabId < 0 || vabId >= MAX_VABS || !vabs[vabId].used)
    {
        return -1;
    }
    v = &vabs[vabId];
    tone = &v->tones[prog & 0x7F][voice_use[voice].tone];
    voice_use[voice].note = new_note;
    voice_use[voice].fine = new_fine;
    spu_voice_set_pitch(voice, note_pitch(tone, new_note, new_fine));
    return 0;
}

short SsUtSetDetVVol(short voice, short detvoll, short detvolr)
{
    if (voice < 0 || voice >= SPU_VOICES)
    {
        return -1;
    }
    spu_voice_set_volume(voice, (int16_t)(detvoll * 0x3FFF / 127), (int16_t)(detvolr * 0x3FFF / 127));
    return 0;
}

/* ---- system --------------------------------------------------------------------- */

static int reverb_type;
static int16_t reverb_l, reverb_r;

void SsInit(void)
{
    spu_init();
    memset(vabs, 0, sizeof(vabs));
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
}

void SsSetMono(void)
{
}

void SsSetStereo(void)
{
}

void SsSetMVol(short voll, short volr)
{
    mvol_l = voll;
    mvol_r = volr;
    spu_set_master_volume((int16_t)(voll * 0x3FFF / 127), (int16_t)(volr * 0x3FFF / 127));
}

void SsSetSerialAttr(char s_num, char attr, char mode)
{
}

void SsSetSerialVol(char s_num, short voll, short volr)
{
}

void SsSeqCalledTbyT(void)
{
}

void SsUtReverbOn(void)
{
    spu_set_reverb(reverb_type, reverb_l, reverb_r);
}

void SsUtReverbOff(void)
{
    spu_set_reverb(0, 0, 0);
}

short SsUtSetReverbType(short type)
{
    reverb_type = type;
    return type;
}

void SsUtSetReverbDepth(short ldepth, short rdepth)
{
    reverb_l = ldepth;
    reverb_r = rdepth;
}

/* ---- sequences ------------------------------------------------------------------- */

#define MAX_SEQS 8

typedef struct
{
    int used;
    int sep;
    int playing[16];
    SsMarkCallbackProc mark[16];
} Seq;

static Seq seqs[MAX_SEQS];

static short open_seq(int sep)
{
    short i;

    for (i = 0; i < MAX_SEQS; i++)
    {
        if (!seqs[i].used)
        {
            memset(&seqs[i], 0, sizeof(seqs[i]));
            seqs[i].used = 1;
            seqs[i].sep = sep;
            return i;
        }
    }
    return -1;
}

static Seq *seq(short n)
{
    return n >= 0 && n < MAX_SEQS && seqs[n].used ? &seqs[n] : NULL;
}

short SsSeqOpen(unsigned long *addr, short vab_id)
{
    return open_seq(0);
}

short SsSepOpen(unsigned long *addr, short vab_id, short seq_num)
{
    return open_seq(1);
}

void SsSeqClose(short n)
{
    if (seq(n)) seqs[n].used = 0;
}

void SsSepClose(short n)
{
    SsSeqClose(n);
}

void SsSeqPlay(short n, char play_mode, short l_count)
{
    if (seq(n)) seqs[n].playing[0] = 1;
}

void SsSeqPause(short n)
{
    if (seq(n)) seqs[n].playing[0] = 0;
}

void SsSeqReplay(short n)
{
    if (seq(n)) seqs[n].playing[0] = 1;
}

void SsSeqStop(short n)
{
    if (seq(n)) seqs[n].playing[0] = 0;
}

void SsSeqSetVol(short n, short voll, short volr)
{
}

void SsSeqSetCrescendo(short n, short vol, long v_time)
{
}

void SsSepPlay(short n, short s, char play_mode, short l_count)
{
    if (seq(n) && s >= 0 && s < 16) seqs[n].playing[s] = 1;
}

void SsSepPause(short n, short s)
{
    if (seq(n) && s >= 0 && s < 16) seqs[n].playing[s] = 0;
}

void SsSepReplay(short n, short s)
{
    if (seq(n) && s >= 0 && s < 16) seqs[n].playing[s] = 1;
}

void SsSepStop(short n, short s)
{
    if (seq(n) && s >= 0 && s < 16) seqs[n].playing[s] = 0;
}

void SsSepSetVol(short n, short s, short voll, short volr)
{
}

void SsSepSetCrescendo(short n, short s, short vol, long v_time)
{
}

short SsIsEos(short n, short s)
{
    return 0;
}

void SsSetMarkCallback(short n, short s, SsMarkCallbackProc proc)
{
    if (seq(n) && s >= 0 && s < 16) seqs[n].mark[s] = proc;
}

void SsChannelMute(short sep_no, short seq_no, long channels)
{
}

/* Hardware thread, each vertical blank: the sequencer tick goes here. */
void psx_snd_vblank(void)
{
}
