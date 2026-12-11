#include "sano_espeak.h"

#include <string.h>

#include <espeak-ng/speak_lib.h>

#define PHONEME_MODE (espeakPHONEMES_IPA | espeakPHONEMES_TIE | ('^' << 8))

static bool s_ready;

bool sano_espeak_start(const char *data_path)
{
  if (s_ready) return true;
  if (espeak_Initialize(AUDIO_OUTPUT_SYNCHRONOUS, 0, data_path, espeakINITIALIZE_DONT_EXIT) <= 0) return false;
  if (espeak_SetVoiceByName("gmw/en-us") != EE_OK) return false;
  s_ready = true;
  return true;
}

int sano_espeak_word(const char *word, int len, char *out, int cap)
{
  char text[64];
  const void *p = text;
  int n = 0;

  if (!s_ready || len <= 0 || len >= (int)sizeof(text) || cap < 2) return 0;
  memcpy(text, word, (size_t)len);
  text[len] = 0;
  /* one call translates one clause; a single word is one, but go on until
   * eSpeak NG says the text is used up */
  for (int guard = 0; p && guard < 4; guard++) {
    const char *ph = espeak_TextToPhonemes(&p, espeakCHARS_UTF8, PHONEME_MODE);
    if (!ph) break;
    for (; *ph && n < cap - 1; ph++) out[n++] = *ph;
  }
  out[n] = 0;
  return n;
}
