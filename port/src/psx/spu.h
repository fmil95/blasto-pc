/*
 * spu.h: the voice-level sound interface.
 *
 * libsnd (and later XA/CD audio) talks to sound hardware only through
 * these calls. spu.c implements them by emulating the PS1 SPU (sound RAM,
 * ADPCM voices, ADSR, reverb); a native mixer that decodes the VAB samples
 * up front could implement the same calls without touching libsnd.
 *
 * Units are the PS1's: addresses are byte offsets in the 512 KB sound RAM,
 * pitch is 0x1000 = 44100 Hz, volumes are 0..0x3FFF, ADSR words are the
 * SPU register format.
 */
#ifndef PSX_SPU_H
#define PSX_SPU_H

#include <stdint.h>

#define SPU_VOICES   24
#define SPU_RAM_SIZE 0x80000

void spu_init(void);
/* Copies ADPCM data into sound RAM. */
void spu_upload(uint32_t addr, const void *data, uint32_t size);
/* Allocates sound RAM for samples (first fit); returns the address or 0. */
uint32_t spu_alloc(uint32_t size);
void spu_free(uint32_t addr);

void spu_voice_set_start(int voice, uint32_t addr);
void spu_voice_set_pitch(int voice, uint16_t pitch);
void spu_voice_set_volume(int voice, int16_t left, int16_t right);
void spu_voice_set_adsr(int voice, uint16_t adsr1, uint16_t adsr2);
void spu_voice_set_reverb(int voice, int on);
void spu_voice_key_on(int voice);
void spu_voice_key_off(int voice);
/* Nonzero while the voice is sounding (envelope not finished). */
int spu_voice_active(int voice);

void spu_set_master_volume(int16_t left, int16_t right);
void spu_set_reverb(int type, int16_t depth_left, int16_t depth_right);

#endif /* PSX_SPU_H */
