/* Pronunciations for the words Emily's dictionary lacks: eSpeak NG's
 * spelling rules work out the sounds, sanoTTS speaks them in her voice.
 * Only eSpeak NG's text half is used; it never makes audio here.
 * Plain C over eSpeak NG's API, also built on the PC:
 * host_tests/run_sano_espeak_check.sh. Not reentrant. */
#ifndef SANO_ESPEAK_H
#define SANO_ESPEAK_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* data_path: the folder that holds espeak-ng-data. */
bool sano_espeak_start(const char *data_path);

/* word[0..len) to eSpeak NG's phonemes (IPA, UTF-8, '^' ties the letters of
 * one sound). Returns the bytes written without the NUL, 0 if there are none.
 * The signature is sano_text_fallback_fn's. */
int sano_espeak_word(const char *word, int len, char *out, int cap);

#ifdef __cplusplus
}
#endif
#endif
