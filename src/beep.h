#ifndef _beep_h_
#define _beep_h_

#include <stdint.h>

/* beep playing */
void beep();
void beep_custom(int duration, int frequency, int wait);
void beep_times(int times);
void unsafe_beep(); /* also beeps while recording */

#ifdef CONFIG_BEEP_SE
/* Queue 48/24 kHz, mono, 16-bit PCM on the ML beep task (non-blocking). */
int beep_queue_wav_pcm(int16_t *buf, int samples, int sample_rate);
#endif

/* wav recording */
void WAV_StartRecord(char* filename);
void WAV_StopRecord();
#endif
