/* Sentence -> what eSpeak NG is asked to say: the SSML text and the voice
 * settings for the sentence's mood. Portable C; host test in
 * host_tests/test_voice_text.c checks the SSML against the strings the
 * listening samples were made from (firmware/voice_samples/voice_text.js),
 * so the board says what was approved by ear.
 *
 * Voice: eSpeak NG with the "tuned rasp" voice file (him_rasp), picked by
 * the owner on Nov 29. Mood settings: the round-2 set he picked it with.
 */
#ifndef HIM_VOICE_TEXT_H
#define HIM_VOICE_TEXT_H
#include "him_text.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HIM_VOICE_NAME "gmw/en-us+him_rasp"
#define HIM_VOICE_SSML_MAX 1024

typedef struct {
  int pitch;                /* espeakPITCH, 0-99 */
  int rate;                 /* espeakRATE, words per minute */
  int volume;               /* espeakVOLUME, 0-200 */
  const char *range;        /* SSML pitch range: x-low, low, medium, high, x-high */
} him_voice_mood_t;

/* Settings for a mood token id (HIM_TOK_GRUMPY..HIM_TOK_SHOCK); anything
 * else gets the GRUMPY settings. */
const him_voice_mood_t *him_voice_mood(int mood_token);

/* Writes the SSML for a sentence (NUL-terminated) and returns its length,
 * or 0 if the sentence is empty. Shouted words are wrapped for emphasis. */
int him_voice_ssml(const him_sentence_t *s, char *out, int cap);

#ifdef __cplusplus
}
#endif
#endif
