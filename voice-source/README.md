# Source of voice.wasm and voice.pack

`voice.wasm` (the two voices of the page) contains eSpeak NG, which is
licensed under the GNU General Public License, version 3 or later. So
`voice.wasm` and `voice.pack` are distributed under GPL-3.0-or-later; the
licence text is in `COPYING` in this folder. This folder is the corresponding
source: where the third-party sources are, the other source files that are
compiled in, and how it is built.

## What is inside

| Part | From | Licence |
|---|---|---|
| eSpeak NG 1.52.0, unmodified (Him's voice; spelling rules for words Emily's dictionary lacks) | https://github.com/espeak-ng/espeak-ng, tag `1.52.0`: `src/libespeak-ng/*.c` (the 28 files listed below), `src/ucd-tools/src/*.c`, `src/include` | GPL-3.0-or-later (`COPYING`); ucd-tools BSD-2-Clause |
| sanoTTS e12nano runtime, unmodified (Emily's voice): `mcu/src/snt_nano.c`, `mcu/include/snt_nano.h`, `snt_port.h` | https://github.com/Ampixa/sanoTTS, commit `aa1deb1e3914cf53e64cd4958d7acc9a4b31ce5a` | MIT (`LICENSE.sanoTTS-MIT.txt`), copyright (c) 2026 Ampixa |
| sanoTTS dictionary text-to-phoneme code, unmodified: `nano_lex_g2p.c/.h`, `nano_lex_tables.c/.h` | the same repository (`esphome/components/sanotts/`) | the repository's GPL-3.0-or-later; its dictionary data is misaki's `us_gold.json` / `us_silver.json`, Apache-2.0 |
| `voice_web.c`, `voice_build.h`, `him_voice_text.c/.h`, `sano_text.c/.h`, `sano_espeak.c/.h`, `him_text.h`, `him_tokens.h`, `config.h` | this folder (from the art piece's firmware and web demo) | GPL-3.0-or-later |

`voice.pack` holds the data files the voices read:

- eSpeak NG's compiled English data, from the official 1.52.0 release
  (`espeak-ng-data/phontab`, `phonindex`, `phondata`, `intonations`,
  `en_dict`, `lang/gmw/en-US`), GPL-3.0-or-later;
- `voices/!v/him_rasp`, the voice file for Him, written for the piece (it is
  a short text file; `tools/voicepack.mjs` shows the pack format, and the
  page's `voice_core.js` reads it);
- sanoTTS's e12nano weights, `front_q8.bin` and `model_q8.bin`, from the
  sanoTTS repository at the commit above
  (`mcu/test/fixtures/en_us_e12nano_short/`). Its licence file says the
  weights are distilled from Kokoro (Apache-2.0) and Piper (MIT) teachers.

## Build

With Zig's C compiler (`zig cc`, here through `python -m ziglang`), `E` the
eSpeak NG source tree's `src` folder and `S` the folder with the sanoTTS
files:

```
zig cc -target wasm32-wasi -mexec-model=reactor -s -std=gnu11 -O2 -ffp-contract=off -fwrapv -w \
  -DLIBESPEAK_NG_EXPORT=1 -DSNT_NANO_FAST_MATH -include voice_build.h \
  -I. -I$E/include -I$E/include/compat -I$E/ucd-tools/src/include -I$S -I$S/g2p \
  voice_web.c him_voice_text.c sano_text.c sano_espeak.c \
  $S/snt_nano.c $S/g2p/nano_lex_g2p.c $S/g2p/nano_lex_tables.c \
  $E/libespeak-ng/{common,mnemonics,error,ieee80,compiledata,compiledict,dictionary,encoding,intonation,langopts,numbers,phoneme,phonemelist,readclause,setlengths,soundicon,spect,ssml,synthdata,synthesize,tr_languages,translate,translateword,voices,wavegen,speech,espeak_api,klatt}.c \
  $E/ucd-tools/src/{case,categories,ctype,proplist,scripts,tostring}.c \
  -lm -o voice.wasm
```

`config.h` here is the eSpeak NG build configuration (no audio device, no
threads, Klatt on); it must be found as `config.h` before eSpeak NG's own.
