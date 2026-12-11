/* Token stream -> sentences for the subtitles (and later the voice).
 * Portable C, no ESP dependencies; host test in host_tests/test_text.c.
 *
 * Rules (spec 2.1, 3.1 and the firmware brief):
 *  - words are joined with spaces, punctuation attaches to the word before
 *  - a sentence ends at . ! ?  It is also cut at a comma once it is 60
 *    characters long, before a word once it is 75, and never exceeds 90
 *  - sentence case; words inside <SHOUT> ... </SHOUT> are shown in CAPS
 *  - a mood tag ends the sentence before it and applies to what follows
 *  - <SPELL> + letter pieces form one word
 *  - <NL> ends the record, <EOS> the story, <EOT> the turn
 *  - yell tokens are not rendered yet (the yell bank comes later); other
 *    tags are ignored
 */
#ifndef HIM_TEXT_H
#define HIM_TEXT_H
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define HIM_SENT_SOFT 60
#define HIM_SENT_HARD 75
#define HIM_SENT_MAX 90

typedef struct {
  char text[HIM_SENT_MAX + 2];     /* NUL-terminated, may be empty when only a boundary is reported */
  uint8_t len;
  uint8_t mood;                    /* token id of the mood in force, 0 = none yet */
  uint8_t shout;                   /* has shouted words */
  uint8_t words;                   /* number of words in text */
  uint32_t shout_mask;             /* bit i set = word i (0-based, first 32) is shouted */
  uint8_t end_record, end_story, end_turn;
} him_sentence_t;

typedef struct {
  him_sentence_t cur;
  uint8_t mood, in_shout, cap_next, last_piece;
} him_text_t;

void him_text_init(him_text_t *t);

/* Forget the unfinished sentence (he was interrupted). */
void him_text_drop(him_text_t *t);

/* Feed one token and its vocabulary text. Returns 1 when *out holds a
 * finished sentence or a boundary (out->len can be 0), else 0. */
int him_text_feed(him_text_t *t, int token, const char *text, int len, him_sentence_t *out);

#ifdef __cplusplus
}
#endif
#endif
