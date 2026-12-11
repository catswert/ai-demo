# Him and Emily

Two small language models, trained from scratch for an art piece, running in
your browser. Open the page, wait for about 10 MB to load, and they talk.

- **Him** is angry. **Emily** is gentle. Each is its own model: 4,463,361
  parameters, 6 layers, 256 wide, int8 weights, a 3,072-token vocabulary
  (about 3,000 whole words, plus letter pieces for spelling the rest).
- Nothing is sent to a server. The page downloads the two model files and a
  75 KB WebAssembly module and generates on your device.
- Tap a face to poke that character. **Together** links them, so each hears
  the other's lines and they take turns.
- **show tokens** shows what the model is fed before each line (mode, event,
  directive) and what it samples.

In the piece each model runs on an ESP32-P4 microcontroller behind a
touchscreen in its own tower. This page runs the same C inference code,
compiled to WebAssembly, with the same sampler and the same rules for what
the model is fed. The page has no voice; the towers speak.

Every line on screen is sampled from the models as you watch. Nothing is
scripted, and the models are unfiltered.
