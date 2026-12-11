#include "sano_text.h"

#include <string.h>

#include "nano_lex_g2p.h"
#include "nano_lex_tables.h"

/* Words of the shared word list (data/chars/c1/vocab.txt) that are not in
 * the sanoTTS dictionary, with phonemes written in that dictionary's own
 * alphabet and style (compare could've = kˈʊdəv, it'd = ˈɪTəd, it'll = ˈɪTᵊl,
 * family = fˈæmᵊli, notices = nˈOTəsᵻz, later = lˈATəɹ, person = pˈɜɹsᵊn).
 * host_tests/run_sano_vocab_check.sh lists the words that need an entry and
 * checks that every symbol here is one the voice knows. Chosen by reading,
 * not by ear: the owner should listen to them. */
static const struct { const char *word, *ph; } EXTRA[] = {
  {"would've", "wˈʊdəv"},
  {"should've", "ʃˈʊdəv"},
  {"must've", "mˈʌstəv"},
  {"there'd", "ðˈɛɹd"},
  {"why'd", "wˈId"},
  {"where'd", "wˈɛɹd"},
  {"that'd", "ðˈæTəd"},
  {"that'll", "ðˈæTᵊl"},
  {"tv", "tˌivˈi"},
  {"costco", "kˈɔstkO"},
  {"hotdog", "hˈɑtdˌɔɡ"},
  {"emily", "ˈɛmᵊli"},
  {"emily's", "ˈɛmᵊliz"},
  {"janice", "ʤˈænəs"},
  {"janice's", "ʤˈænəsᵻz"},
  {"henson", "hˈɛnsᵊn"},
  {"hendrick", "hˈɛndɹɪk"},
  {"straighter", "stɹˈATəɹ"},
  {"tighter", "tˈITəɹ"},
  {"piezoning", "pˈIzˌOnɪŋ"},
  {"imma", "ˈɪmə"},
};
#define N_EXTRA ((int)(sizeof(EXTRA) / sizeof(EXTRA[0])))

int sano_text_extra_count(void) { return N_EXTRA; }
const char *sano_text_extra_word(int i) { return EXTRA[i].word; }
const char *sano_text_extra_phonemes(int i) { return EXTRA[i].ph; }

/* one Unicode character to the voice's id, -1 if it has none */
static int id_of(uint32_t cp)
{
  for (int code = 1; code <= NANO_LEX_PH_COUNT; code++)
    if (NANO_LEX_PH_CP[code] == cp) return NANO_LEX_PH_ID[code];
  return -1;
}

static uint32_t next_cp(const char **p)
{
  const unsigned char *s = (const unsigned char *)*p;
  uint32_t cp = s[0];
  int more = cp >= 0xF0 ? 3 : cp >= 0xE0 ? 2 : cp >= 0xC0 ? 1 : 0;
  if (more) cp &= 0x3Fu >> more;
  s++;
  while (more-- > 0 && (*s & 0xC0) == 0x80) cp = (cp << 6) | (*s++ & 0x3F);
  *p = (const char *)s;
  return cp;
}

static int is_end_punct(char c) { return c == '.' || c == ',' || c == '!' || c == '?' || c == ';' || c == ':'; }

/* the table entry for text[0..len), -1 if none */
static int find_extra(const char *w, int len)
{
  for (int i = 0; i < N_EXTRA; i++)
    if ((int)strlen(EXTRA[i].word) == len && memcmp(EXTRA[i].word, w, (size_t)len) == 0) return i;
  return -1;
}

/* ---- words the dictionary lacks: eSpeak NG's phonemes in the voice's alphabet ----
 *
 * eSpeak NG writes IPA; sanoTTS's dictionary (misaki's) writes one letter for
 * each diphthong and affricate and has its own habits. The table follows
 * misaki's own eSpeak fallback and was then tuned against the dictionary:
 * host_tests/run_sano_espeak_check.sh says how often the result equals the
 * dictionary's entry for words that have one. '^' is eSpeak NG's tie between
 * the letters of one sound. First match wins, so longer entries come first. */
static const struct { const char *from, *to; } E2S[] = {
  {"ʔˌn̩", "tn"}, {"ʔn̩", "tn"}, {"ɜː^ɹ", "ɜɹ"}, {"ʊ^ɹɹ", "ʊɹ"}, {"ɜːɹ", "ɜɹ"},
  {"a^ɪ", "I"}, {"a^ʊ", "W"}, {"e^ɪ", "A"}, {"ɔ^ɪ", "Y"}, {"o^ʊ", "O"}, {"d^ʒ", "ʤ"}, {"t^ʃ", "ʧ"},
  {"ə^l", "ᵊl"}, {"ɚɹ", "əɹ"}, {"ɜː", "ɜɹ"}, {"ʔn", "tn"}, {"n̩", "ᵊn"}, {"l̩", "ᵊl"}, {"m̩", "ᵊm"},
  {"ɹɹ", "ɹ"}, {"ɪə", "iə"},
  {"ɚ", "əɹ"}, {"ɝ", "ɜɹ"}, {"ʔ", "t"}, {"ɾ", "T"}, {"ɐ", "ə"}, {"r", "ɹ"}, {"x", "k"}, {"ç", "k"},
  {"ɬ", "l"}, {"ɫ", "l"}, {"e", "A"}, {"o", "ɔ"}, {"a", "ɑ"}, {"ɒ", "ɑ"}, {"g", "ɡ"},
  {"ː", ""}, {"^", ""}, {"\xCC\xA9", ""}, {"\xCC\x83", ""}, {" ", ""},
};
#define N_E2S ((int)(sizeof(E2S) / sizeof(E2S[0])))

static int starts(const char *s, const char *prefix)
{
  while (*prefix) if (*s++ != *prefix++) return 0;
  return 1;
}

static int is_vowel_at(const char *s)
{
  static const char *const V[] = {"A", "I", "O", "W", "Y", "i", "u", "æ", "ɑ", "ɔ", "ə", "ɛ", "ɜ", "ɪ", "ʊ", "ʌ", "ᵻ", "ᵊ", "ˈ", "ˌ"};
  for (int i = 0; i < (int)(sizeof(V) / sizeof(V[0])); i++)
    if (starts(s, V[i])) return 1;
  return 0;
}

int sano_text_from_espeak(const char *ipa, char *out, int cap)
{
  static char tmp[256];
  int n = 0, m = 0;

  if (!ipa || !out || cap < 1) return 0;
  while (*ipa) {
    int hit = -1;
    for (int i = 0; i < N_E2S && hit < 0; i++)
      if (starts(ipa, E2S[i].from)) hit = i;
    if (hit >= 0) {
      for (const char *q = E2S[hit].to; *q && n < (int)sizeof(tmp) - 1; q++) tmp[n++] = *q;
      ipa += strlen(E2S[hit].from);
    } else {
      /* one whole character, so the next comparison starts on a boundary */
      do { if (n < (int)sizeof(tmp) - 1) tmp[n++] = *ipa; ipa++; } while ((*ipa & 0xC0) == 0x80);
    }
  }
  tmp[n] = 0;

  /* Two habits of the dictionary that depend on what follows:
   *   the weak vowel before the stressed syllable is ə (before, remember), ᵻ only after it (wanted)
   *   syllabic l before a vowel is a plain əl (naturally) */
  for (int i = 0; i < n && m < cap - 4;) {
    if (starts(tmp + i, "ᵻ") && strstr(tmp + i, "ˈ")) {
      memcpy(out + m, "ə", 2); m += 2; i += 3;
    } else if (starts(tmp + i, "ᵊl") && is_vowel_at(tmp + i + 4)) {
      memcpy(out + m, "ə", 2); m += 2; i += 3;
    } else {
      do { out[m++] = tmp[i++]; } while ((tmp[i] & 0xC0) == 0x80 && m < cap - 1);
    }
  }
  out[m] = 0;
  return m;
}

static sano_text_fallback_fn s_fallback;
static unsigned s_spelled;

void sano_text_set_fallback(sano_text_fallback_fn fn) { s_fallback = fn; }
unsigned sano_text_spelled(void) { return s_spelled; }

/* 1 when the dictionary has nothing for text[0..len) said alone */
static int is_unknown(const char *w, int len)
{
  static int32_t ids[NANO_LEX_MAX_TOKENS];
  char word[64];
  nano_lex_g2p_stats_t gs;
  if (len <= 0 || len >= (int)sizeof(word)) return 0;
  memcpy(word, w, (size_t)len);
  word[len] = 0;
  nano_lex_g2p_text_to_ids(word, ids, NANO_LEX_MAX_TOKENS);
  nano_lex_g2p_get_stats(&gs);
  return gs.oov_words > 0;
}

/* the fallback's phonemes for text[0..len) in the voice's alphabet; 0 if none it can say */
static int spell_out(const char *w, int len, char *out, int cap)
{
  static char raw[256];
  int symbols = 0;
  if (!s_fallback || s_fallback(w, len, raw, sizeof(raw)) <= 0) return 0;
  if (sano_text_from_espeak(raw, out, cap) <= 0) return 0;
  for (const char *q = out; *q;) symbols += id_of(next_cp(&q)) >= 0;
  return symbols;
}

typedef struct {
  int32_t *out;
  int cap, n;                 /* n counts <bos>; room is kept for <eos> */
  unsigned skipped;
  int rc;
} emit_t;

static void put(emit_t *e, int id)
{
  if (id < 0) return;
  if (e->n < e->cap - 1) e->out[e->n++] = id;
  else e->rc = NANO_LEX_E_CAP;
}

static void put_space(emit_t *e)
{
  int sp = id_of(' ');
  if (e->n > 1 && e->out[e->n - 1] != sp) put(e, sp);
}

/* ordinary words: sanoTTS's own text step */
static void put_plain(emit_t *e, const char *text, int len)
{
  static char seg[NANO_LEX_MAX_CHARS + 1];
  static int32_t ids[NANO_LEX_MAX_TOKENS];
  nano_lex_g2p_stats_t gs;
  int n;
  while (len > 0 && text[len - 1] == ' ') len--;
  while (len > 0 && text[0] == ' ') { text++; len--; }
  if (len <= 0) return;
  if (len > NANO_LEX_MAX_CHARS) len = NANO_LEX_MAX_CHARS;
  memcpy(seg, text, (size_t)len);
  seg[len] = 0;
  n = nano_lex_g2p_text_to_ids(seg, ids, NANO_LEX_MAX_TOKENS);
  if (n == NANO_LEX_E_CAP) { n = NANO_LEX_MAX_TOKENS; e->rc = NANO_LEX_E_CAP; }
  if (n == NANO_LEX_E_NO_SYMBOLS || n == NANO_LEX_E_EMPTY_TEXT) n = 0;      /* nothing sayable in this piece */
  nano_lex_g2p_get_stats(&gs);
  e->skipped += gs.oov_words;
  if (n < 0) { e->rc = n; return; }
  if (n > 2) put_space(e);
  for (int i = 1; i < n - 1; i++) put(e, ids[i]);                           /* without its <bos> and <eos> */
}

int sano_text_to_ids(const char *text, int32_t *out, int cap, unsigned *skipped)
{
  emit_t e = {out, cap, 0, 0, 0};
  const char *p = text, *plain = text;
  int any = 0;

  if (skipped) *skipped = 0;
  if (!text || !out) return NANO_LEX_E_NULL_ARG;
  if (cap < 2) return NANO_LEX_E_BAD_CAP;

  /* Without a table word the sentence goes to sanoTTS's text step whole,
   * and that is the end of it unless the dictionary lacked a word and there
   * is a fallback to ask. */
  while (*p && !any) {
    const char *w;
    int len;
    while (*p == ' ') p++;
    w = p;
    while (*p && *p != ' ') p++;
    len = (int)(p - w);
    while (len > 0 && is_end_punct(w[len - 1])) len--;
    any = find_extra(w, len) >= 0;
  }
  if (!any) {
    nano_lex_g2p_stats_t gs;
    int n = nano_lex_g2p_text_to_ids(text, out, cap);
    nano_lex_g2p_get_stats(&gs);
    if (!gs.oov_words || !s_fallback) {
      if (skipped) *skipped = gs.oov_words;
      return n;
    }
  }

  /* Otherwise: the stretches between table words and unknown words go
   * through that step one by one, and each such word's phonemes (from the
   * table, or from the fallback) are put in between. */
  out[e.n++] = NANO_LEX_ID_BOS;
  p = text;
  while (*p) {
    static char spelled[256];
    const char *w, *ph = NULL;
    int len, core, x;
    while (*p == ' ') p++;
    w = p;
    while (*p && *p != ' ') p++;
    len = core = (int)(p - w);
    while (core > 0 && is_end_punct(w[core - 1])) core--;
    x = find_extra(w, core);
    if (x >= 0) {
      ph = EXTRA[x].ph;
    } else if (s_fallback && is_unknown(w, core)) {
      if (spell_out(w, core, spelled, sizeof(spelled))) {
        ph = spelled;
        s_spelled++;
      } else {
        ph = "";                       /* nothing sayable: left out, and counted */
        e.skipped++;
      }
    }
    if (!ph) continue;
    put_plain(&e, plain, (int)(w - plain));
    put_space(&e);
    for (const char *q = ph; *q;) put(&e, id_of(next_cp(&q)));
    for (int i = core; i < len; i++) put(&e, id_of((unsigned char)w[i]));   /* its , . ! ? */
    plain = p;
  }
  put_plain(&e, plain, (int)(p - plain));
  out[e.n++] = NANO_LEX_ID_EOS;
  if (skipped) *skipped = e.skipped;
  if (e.rc == NANO_LEX_E_CAP) return NANO_LEX_E_CAP;
  if (e.rc < 0) return e.rc;
  return e.n > 2 ? e.n : NANO_LEX_E_NO_SYMBOLS;
}
