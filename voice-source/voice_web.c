/* Web demo: the two voices, as a WebAssembly module.
 *
 * Built from the same sources the boards run, unchanged:
 *   eSpeak NG 1.52.0 (firmware/third_party/espeak-ng, config.h from
 *     firmware/him/components/espeak_ng/config)                 Him's voice
 *   firmware/him/main/him_voice_text.c     sentence -> SSML and mood settings
 *   sanoTTS e12nano (firmware/third_party/sanotts: snt_nano.c, g2p)  Emily's voice
 *   firmware/him/main/sano_text.c, sano_espeak.c   her text step and the
 *     eSpeak NG spelling-rule fallback for words her dictionary lacks
 *
 * What this file adds is what firmware/him/main/voice_espeak.c, voice_sano.c
 * and voice.c do around them (the calls, the loudness lift), without
 * FreeRTOS: one sentence in, its whole audio out. The page makes one
 * instance per character, as each board runs one voice.
 *
 * eSpeak NG is GPL-3.0-or-later, so this module as a whole is distributed
 * under GPL-3.0-or-later.
 */
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <espeak-ng/speak_lib.h>

#include "him_text.h"
#include "him_voice_text.h"
#include "nano_lex_g2p.h"
#include "sano_espeak.h"
#include "sano_text.h"
#include "snt_nano.h"
#include "snt_port.h"

#if defined(__wasm__)
#define EXPORT(name) __attribute__((export_name(#name)))
#else
#define EXPORT(name)
#endif

#ifndef DATA_ROOT
#define DATA_ROOT "/espk"              /* holds espeak-ng-data, as ESPEAK_ROMFS_ROOT on the board */
#endif
#define SNT_R00_SEED 2236265385529901705ull   /* firmware/common/snt_port_p4.h */
#define SANO_ARENA (128 * 1024)        /* the working memory Emily's board ends up with (voice_sano.c tries 176..112 KB) */

/* voice.c: loudness. The gain lifts each voice so its loud parts reach full
 * scale; what would go over is rounded off above the knee. */
#define GAIN_HIM 1.6f
#define GAIN_EMILY 2.8f
#define KNEE 24000.0f

enum { WHO_HIM = 0, WHO_EMILY = 1 };

static int s_who = -1, s_rate, s_raw;
static float s_gain = 1.0f;
static him_sentence_t s_sent;
static int16_t *s_pcm;
static int s_pcm_n, s_pcm_cap;
static int s_peak;
static uint32_t s_limited, s_spelled, s_skipped;
static void *s_arena;
static const void *s_front, *s_dec;

/* ---- sanoTTS port layer: the scalar kernels of host_tests/tts_check.c ---- */
int32_t snt_dot_s8(const int8_t *a, const int8_t *b, int len)
{
  int32_t y = 0;
  for (int i = 0; i < len; i++) y += (int32_t)a[i] * b[i];
  return y;
}
void snt_matvec_s8(const int8_t *act, const int8_t *w, int32_t *out, int rows, int len)
{
  for (int r = 0; r < rows; r++) out[r] = snt_dot_s8(act, w + (size_t)r * len, len);
}
int32_t snt_dot_s16s8(const int16_t *a, const int8_t *b, int len)
{
  int32_t y = 0;
  for (int i = 0; i < len; i++) y += (int32_t)a[i] * b[i];
  return y;
}
void snt_matvec_s16s8(const int16_t *act, const int8_t *w, int32_t *out, int rows, int len)
{
  for (int r = 0; r < rows; r++) out[r] = snt_dot_s16s8(act, w + (size_t)r * len, len);
}
int snt_weights_resident(const void *p) { (void)p; return 1; }
void snt_par_run(snt_par_fn f, int n, void *ctx) { f(0, n, ctx); }
int64_t snt_now_us(void) { return 0; }
int snt_scratch_id(void) { return 0; }

/* ---- audio out ---- */
static int16_t lift(float v)                      /* voice.c lift() */
{
  float a = fabsf(v);
  if (a > (float)s_peak) s_peak = (int)a;
  if (s_raw) return (int16_t)(v > 32767.0f ? 32767.0f : v < -32768.0f ? -32768.0f : v);
  a *= s_gain;
  if (a > KNEE) {
    a = KNEE + (32767.0f - KNEE) * tanhf((a - KNEE) / (32767.0f - KNEE));
    s_limited++;
  }
  return (int16_t)(v < 0 ? -a : a);
}

static int room(int n)
{
  if (s_pcm_n + n > s_pcm_cap) {
    int cap = s_pcm_cap ? s_pcm_cap * 2 : 1 << 17;
    int16_t *p;
    while (cap < s_pcm_n + n) cap *= 2;
    p = (int16_t *)realloc(s_pcm, (size_t)cap * sizeof(int16_t));
    if (!p) return 0;
    s_pcm = p;
    s_pcm_cap = cap;
  }
  return 1;
}

static int espeak_cb(short *wav, int n, espeak_EVENT *events)   /* voice_espeak.c synth_cb + voice_emit_s16 */
{
  (void)events;
  if (!wav || n <= 0) return 0;
  if (!room(n)) return 1;
  for (int i = 0; i < n; i++) s_pcm[s_pcm_n++] = lift((float)wav[i]);
  return 0;
}

static int sano_cb(const float *pcm, int n, void *user)         /* voice_sano.c pcm_cb + voice_emit_f32 */
{
  (void)user;
  if (!room(n)) return 1;
  for (int i = 0; i < n; i++) s_pcm[s_pcm_n++] = lift(pcm[i] * 32767.0f);
  return 0;
}

/* ---- Emily: voice_sano.c say_text() ---- */
static void sano_say_text(const char *text, int len, int depth)
{
  static int32_t ids[NANO_LEX_MAX_TOKENS];
  static char buf[HIM_SENT_MAX + 2];
  unsigned skipped = 0, spelled = sano_text_spelled();
  snt_nano_config cfg;
  snt_nano_stats st;
  int n, rc;

  if (len <= 0) return;
  memcpy(buf, text, (size_t)len);
  buf[len] = 0;
  for (int i = 0; i < len; i++)
    if (buf[i] >= 'A' && buf[i] <= 'Z') buf[i] = (char)(buf[i] + 32);

  n = sano_text_to_ids(buf, ids, NANO_LEX_MAX_TOKENS, &skipped);   /* sanoTTS's dictionary + the extra words */
  if (n == NANO_LEX_E_CAP) n = NANO_LEX_MAX_TOKENS;
  if (n < 0) return;
  s_spelled += sano_text_spelled() - spelled;
  s_skipped += skipped;

  memset(&cfg, 0, sizeof(cfg));
  memset(&st, 0, sizeof(st));
  cfg.front_blob = s_front;
  cfg.dec_blob = s_dec;
  cfg.arena = s_arena;
  cfg.arena_size = SANO_ARENA;
  cfg.noise_seed = SNT_R00_SEED;
  rc = snt_nano_synthesize(&cfg, ids, n, sano_cb, NULL, &st);
  if (rc == -2 && depth < 2) {                    /* out of working memory: halve it */
    int mid = len / 2, cut = -1;
    for (int d = 0; d < mid && cut < 0; d++) {
      if (text[mid - d] == ' ') cut = mid - d;
      else if (text[mid + d] == ' ') cut = mid + d;
    }
    if (cut > 0) {
      sano_say_text(text, cut, depth + 1);
      sano_say_text(text + cut + 1, len - cut - 1, depth + 1);
    }
  }
}

/* ---- exports ---- */
static const char *s_root = DATA_ROOT;
static char s_ssml[HIM_VOICE_SSML_MAX];
static int s_set[3];
void voice_set_root(const char *root) { s_root = root; }      /* the PC test build reads real files */

/* 16-byte aligned memory with 32 readable bytes after it, never freed
 * (for the two sanoTTS weight files; snt_port.h asks for the padding). */
EXPORT(voice_alloc) uint8_t *voice_alloc(uint32_t size)
{
  uint8_t *p = (uint8_t *)calloc(1, (size_t)size + 64);
  if (!p) return NULL;
  return (uint8_t *)(((uintptr_t)p + 16) & ~(uintptr_t)15);
}

/* Him: eSpeak NG with the "tuned rasp" voice file (voice_espeak.c init).
 * 0 ok, -1 eSpeak NG did not start or the voice was not found. */
EXPORT(voice_init_him) int voice_init_him(void)
{
  int rate = espeak_Initialize(AUDIO_OUTPUT_SYNCHRONOUS, 0, s_root, espeakINITIALIZE_DONT_EXIT);
  if (rate <= 0 || espeak_SetVoiceByName(HIM_VOICE_NAME) != EE_OK) return -1;
  espeak_SetSynthCallback(espeak_cb);
  s_who = WHO_HIM;
  s_rate = rate;
  s_gain = GAIN_HIM;
  return 0;
}

/* Emily: sanoTTS e12nano; front and dec are front_q8.bin and model_q8.bin
 * in voice_alloc() memory (voice_sano.c init). 0 ok, -1 out of memory,
 * -2 the unknown-word fallback did not start (she still speaks; such words
 * are skipped, as the board logs it). */
EXPORT(voice_init_emily) int voice_init_emily(const void *front, const void *dec)
{
  s_front = front;
  s_dec = dec;
  s_arena = voice_alloc(SANO_ARENA);
  if (!s_arena) return -1;
  s_who = WHO_EMILY;
  s_rate = 24000;
  s_gain = GAIN_EMILY;
  if (!sano_espeak_start(s_root)) return -2;
  sano_text_set_fallback(sano_espeak_word);
  return 0;
}

/* The sentence to say: write its text (as him_text.c made it) here. */
EXPORT(voice_text_buf) char *voice_text_buf(void) { return s_sent.text; }
EXPORT(voice_text_cap) int voice_text_cap(void) { return HIM_SENT_MAX + 1; }

/* Say it. mood = the sentence's mood token, shout_mask = bit i set when
 * word i is shouted (him_sentence_t). Returns the number of samples, mono
 * 16-bit at voice_rate(), at voice_pcm(); 0 if there is nothing to say. */
EXPORT(voice_say) int voice_say(int len, int mood, uint32_t shout_mask, int words)
{
  if (s_who < 0 || len <= 0 || len > HIM_SENT_MAX) return 0;
  s_sent.text[len] = 0;
  s_sent.len = (uint8_t)len;
  s_sent.mood = (uint8_t)mood;
  s_sent.shout_mask = shout_mask;
  s_sent.shout = shout_mask != 0;
  s_sent.words = (uint8_t)words;
  s_pcm_n = 0;
  s_peak = 0;
  s_limited = 0;
  if (s_who == WHO_HIM) {                         /* voice_espeak.c say() */
    char *ssml = s_ssml;
    const him_voice_mood_t *m = him_voice_mood(s_sent.mood);
    int n = him_voice_ssml(&s_sent, ssml, sizeof(s_ssml));
    if (!n) return 0;
    s_set[0] = m->pitch;
    s_set[1] = m->rate;
    s_set[2] = m->volume;
    espeak_SetParameter(espeakPITCH, m->pitch, 0);
    espeak_SetParameter(espeakRATE, m->rate, 0);
    espeak_SetParameter(espeakVOLUME, m->volume, 0);
    espeak_Synth(ssml, (size_t)n + 1, 0, POS_CHARACTER, 0, espeakCHARS_UTF8 | espeakSSML, NULL, NULL);
    espeak_Synchronize();
  } else {
    sano_say_text(s_sent.text, s_sent.len, 0);    /* voice_sano.c say() */
  }
  return s_pcm_n;
}

/* For the tests. raw: leave the loudness lift out, to compare with the
 * engines' own output. voice_say_ids: Emily's engine on ready-made sound ids
 * (sanoTTS's golden sentence), durs = its fixed sound lengths or NULL. */
EXPORT(voice_raw) void voice_raw(int on) { s_raw = on; }
/* What Him's engine was last asked to say, and with which pitch, rate and
 * volume (i = 0, 1, 2), to give the same to the official espeak-ng program. */
EXPORT(voice_last_ssml) const char *voice_last_ssml(void) { return s_ssml; }
EXPORT(voice_last_setting) int voice_last_setting(int i) { return i >= 0 && i < 3 ? s_set[i] : 0; }
EXPORT(voice_ids_buf) int32_t *voice_ids_buf(void)
{
  static int32_t ids[2 * NANO_LEX_MAX_TOKENS];
  return ids;
}
EXPORT(voice_say_ids) int voice_say_ids(int n, int with_durs)
{
  snt_nano_config cfg;
  snt_nano_stats st;
  if (s_who != WHO_EMILY || n <= 0 || n > NANO_LEX_MAX_TOKENS) return 0;
  memset(&cfg, 0, sizeof(cfg));
  memset(&st, 0, sizeof(st));
  cfg.front_blob = s_front;
  cfg.dec_blob = s_dec;
  cfg.arena = s_arena;
  cfg.arena_size = SANO_ARENA;
  cfg.noise_seed = SNT_R00_SEED;
  cfg.dur_override = with_durs ? voice_ids_buf() + NANO_LEX_MAX_TOKENS : NULL;
  s_pcm_n = 0;
  s_peak = 0;
  s_limited = 0;
  if (snt_nano_synthesize(&cfg, voice_ids_buf(), n, sano_cb, NULL, &st) < 0) return 0;
  return s_pcm_n;
}

EXPORT(voice_pcm) const int16_t *voice_pcm(void) { return s_pcm; }
EXPORT(voice_rate) int voice_rate(void) { return s_rate; }
EXPORT(voice_peak) int voice_peak(void) { return s_peak; }             /* loudest sample before the gain */
EXPORT(voice_limited) uint32_t voice_limited(void) { return s_limited; }
EXPORT(voice_spelled) uint32_t voice_spelled(void) { return s_spelled; }   /* Emily: words said by spelling rules so far */
EXPORT(voice_skipped) uint32_t voice_skipped(void) { return s_skipped; }

/* The WebAssembly C library has no tmpnam(); eSpeak NG only names it in the
 * sound-icon code, which the page never reaches. */
#if defined(__wasm__)
char *tmpnam(char *s) { (void)s; return NULL; }
#endif
