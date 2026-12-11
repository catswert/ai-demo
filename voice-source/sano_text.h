/* Text to sanoTTS phoneme ids, with a pronunciation table for the words of
 * the models' word list that sanoTTS's fixed dictionary does not have (it
 * would drop them without a sound), and a fallback for every other word it
 * does not have. Plain C, also built on the PC:
 * host_tests/run_sano_vocab_check.sh. */
#ifndef SANO_TEXT_H
#define SANO_TEXT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* text: lowercase UTF-8, one sentence. Writes <bos> ... <eos> like
 * nano_lex_g2p_text_to_ids() and returns the count, or that function's
 * negative code. *skipped (may be NULL) gets the number of words that still
 * had no pronunciation. Not reentrant. */
int sano_text_to_ids(const char *text, int32_t *out, int cap, unsigned *skipped);

/* A word that is in neither the dictionary nor the table can be handed to a
 * fallback that returns its phonemes as eSpeak NG writes them (IPA, UTF-8,
 * '^' as the tie inside one sound); see sano_espeak.h. Returns the bytes
 * written, 0 for "none". With no fallback set such a word is skipped. */
typedef int (*sano_text_fallback_fn)(const char *word, int len, char *out, int cap);
void sano_text_set_fallback(sano_text_fallback_fn fn);
unsigned sano_text_spelled(void);            /* words said through the fallback so far */

/* eSpeak NG's phonemes to the voice's alphabet. Returns the bytes written. */
int sano_text_from_espeak(const char *ipa, char *out, int cap);

/* The pronunciation table, for the PC check. */
int sano_text_extra_count(void);
const char *sano_text_extra_word(int i);
const char *sano_text_extra_phonemes(int i);

#ifdef __cplusplus
}
#endif
#endif
