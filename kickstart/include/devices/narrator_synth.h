#ifndef AMIGAOS68K_NARRATOR_SYNTH_H
#define AMIGAOS68K_NARRATOR_SYNTH_H

/* Clean-room English-to-ARPAbet translator & Klatt-style 3-formant speech synth
 * for translator.library, narrator.device, and Workbench Say.
 * Pure C11, host-clean & MSVC-clean (zero math.h/libm, zero VLAs, zero extensions).
 */
#include "wb_port.h"

#define NARRATOR_SAMPLE_RATE 16000U
#define NARRATOR_MAX_SAMPLES 160000U /* 10 seconds at 16 kHz mono 16-bit */

LONG  narrator_translate_english(const char *in, LONG inlen, char *out, LONG outlen);
ULONG narrator_synth_phonemes(const char *phonemes, int pitch_pct, int speed_pct,
                              BOOL female, int16_t *pcm_out, ULONG max_samples);
ULONG narrator_synth_text(const char *text, int pitch_pct, int speed_pct,
                          BOOL female, int16_t *pcm_out, ULONG max_samples);
void  narrator_play_pcm16(const int16_t *pcm, ULONG count, ULONG rate);

#endif
