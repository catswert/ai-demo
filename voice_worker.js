// The voices on their own thread, so making a sentence's audio never holds up
// the faces or the models. site/sound.js talks to it.
import { loadVoices } from './voice_core.js';

let voices = null;

self.onmessage = async (e) => {
  const m = e.data;
  try {
    if (m.type === 'load') {
      voices = await loadVoices();
      self.postMessage({ type: 'ready', rates: voices.map((v) => v.rate) });
    } else if (m.type === 'say') {
      const t0 = performance.now(), v = voices[m.who], r = v.say(m.s);
      self.postMessage({ type: 'pcm', id: m.id, pcm: r.pcm, rate: v.rate, ms: performance.now() - t0 }, [r.pcm.buffer]);
    }
  } catch (err) {
    self.postMessage(m.type === 'say' ? { type: 'pcm', id: m.id, failed: String(err && err.message || err) }
      : { type: 'failed', message: String(err && err.message || err) });
  }
};
