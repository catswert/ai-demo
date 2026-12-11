#include "him_voice_text.h"
#include "him_tokens.h"

#include <stdio.h>
#include <string.h>

/* Keep in step with ESPEAK_MOOD in firmware/voice_samples/render.js. */
static const him_voice_mood_t MOODS[5] = {
  /* GRUMPY */ {32, 160, 110, "medium"},
  /* RAGE   */ {48, 195, 170, "x-high"},
  /* SULK   */ {22, 120, 80, "x-low"},
  /* SMUG   */ {42, 150, 110, "high"},
  /* SHOCK  */ {62, 205, 140, "high"},
};

const him_voice_mood_t *him_voice_mood(int mood_token)
{
  if (mood_token >= HIM_TOK_GRUMPY && mood_token <= HIM_TOK_SHOCK) return &MOODS[mood_token - HIM_TOK_GRUMPY];
  return &MOODS[0];
}

#define SHOUT_OPEN "<prosody volume=\"x-loud\" pitch=\"+25%\"><emphasis level=\"strong\">"
#define SHOUT_CLOSE "</emphasis></prosody>"

typedef struct { char *p; int left; int ok; } out_t;

static void put(out_t *o, const char *s, int n)
{
  if (n > o->left) { o->ok = 0; return; }
  memcpy(o->p, s, (size_t)n);
  o->p += n;
  o->left -= n;
}
static void puts_(out_t *o, const char *s) { put(o, s, (int)strlen(s)); }

static int build(const him_sentence_t *s, char *out, int cap, int with_shout)
{
  out_t o = {out, cap - 1, 1};
  const him_voice_mood_t *m = him_voice_mood(s->mood);
  int word = 0, in_shout = 0, i = 0;

  puts_(&o, "<speak><prosody range=\"");
  puts_(&o, m->range);
  puts_(&o, "\">");
  while (i < s->len) {
    int start = i, shout;
    while (i < s->len && s->text[i] != ' ') i++;
    shout = with_shout && word < 32 && ((s->shout_mask >> word) & 1u);
    if (shout != in_shout) {
      if (in_shout) puts_(&o, SHOUT_CLOSE);      /* close before the space, as the samples did */
      if (word) put(&o, " ", 1);
      if (shout) puts_(&o, SHOUT_OPEN);
      in_shout = shout;
    } else if (word) {
      put(&o, " ", 1);
    }
    for (int k = start; k < i; k++) {
      char ch = s->text[k];
      if (ch >= 'A' && ch <= 'Z') ch = (char)(ch + 32);  /* capitals would be read as abbreviations */
      put(&o, &ch, 1);
    }
    word++;
    while (i < s->len && s->text[i] == ' ') i++;
  }
  if (in_shout) puts_(&o, SHOUT_CLOSE);
  puts_(&o, "</prosody></speak>");
  *o.p = 0;
  return o.ok ? (int)(o.p - out) : -1;
}

int him_voice_ssml(const him_sentence_t *s, char *out, int cap)
{
  int n;
  if (!s->len || cap < 64) return 0;
  n = build(s, out, cap, 1);
  if (n < 0) n = build(s, out, cap, 0);          /* too many shout spans to fit: say it plain */
  return n < 0 ? 0 : n;
}
