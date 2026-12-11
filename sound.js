// Sound for the page: the two voices (voice_core.js, on a worker thread) and
// the speaker (Web Audio). What firmware/him/main/voice.c and audio.c are on
// a tower. A browser only lets a page play after a tap, so sound starts off.

export class Sound {
  constructor() {
    this.state = 'idle';               // idle, loading, ready, failed
    this.error = '';
    this.ctx = null;
    this.out = null;
    this.worker = null;
    this.local = null;                 // the voices on this thread, where a worker cannot run them
    this.jobs = new Map();
    this.nextId = 1;
    this.playing = null;
    this.made = [{ ms: 0, audioMs: 0, n: 0 }, { ms: 0, audioMs: 0, n: 0 }];   // per voice: time to make, length of audio, sentences
    this.loading = null;
  }

  // Fetch and start both voices. Safe to call more than once.
  load() {
    if (!this.loading) {
      this.state = 'loading';
      this.loading = this.startWorker().catch(() => this.startLocal()).then(
        () => { this.state = 'ready'; },
        (e) => { this.state = 'failed'; this.error = String(e && e.message || e); });
    }
    return this.loading;
  }

  startWorker() {
    return new Promise((resolve, reject) => {
      const w = new Worker(new URL('./voice_worker.js', import.meta.url), { type: 'module' });
      w.onmessage = (e) => {
        const m = e.data;
        if (m.type === 'ready') {
          this.worker = w;
          resolve();
        } else if (m.type === 'failed') {
          w.terminate();
          reject(new Error(m.message));
        } else if (m.type === 'pcm') {
          const job = this.jobs.get(m.id);
          this.jobs.delete(m.id);
          if (job) job(m);
        }
      };
      w.onerror = (e) => {             // also how a browser without module workers answers
        if (e.preventDefault) e.preventDefault();
        if (!this.worker) reject(new Error(e.message || 'the voice worker did not start'));
      };
      w.postMessage({ type: 'load' });
    });
  }

  async startLocal() {
    const core = await import('./voice_core.js');
    this.local = await core.loadVoices();
  }

  // Call from a tap: makes the speaker and lets it play.
  unlock() {
    const AC = window.AudioContext || window.webkitAudioContext;
    if (!AC) {
      this.state = 'failed';
      this.error = 'this browser has no Web Audio';
      return false;
    }
    if (!this.ctx) {
      this.ctx = new AC();
      this.out = this.ctx.createGain();
      this.out.connect(this.ctx.destination);
    }
    // iPhone: play like a media app, so the ring/silent switch does not mute the page
    try { if (navigator.audioSession) navigator.audioSession.type = 'playback'; } catch (e) { /* older Safari */ }
    this.ctx.resume();
    const src = this.ctx.createBufferSource();       // a moment of silence inside the tap, which Safari wants
    src.buffer = this.ctx.createBuffer(1, 1, 22050);
    src.connect(this.ctx.destination);
    src.start();
    return true;
  }

  canPlay() { return this.state === 'ready' && !!this.ctx && this.ctx.state === 'running'; }
  resume() { if (this.ctx && this.ctx.state !== 'running') this.ctx.resume(); }

  // A sentence (engine.js Brain.sentence()) to audio: { pcm: Int16Array, rate, ms }.
  request(s) {
    const who = s.who, job = { text: s.text, mood: s.mood, shoutMask: s.shoutMask, words: s.words };
    const count = (a) => {
      const m = this.made[who];
      m.ms += a.ms;
      m.audioMs += a.pcm.length * 1000 / a.rate;
      m.n++;
      return a;
    };
    if (this.local) {
      return new Promise((resolve) => {
        const t0 = performance.now(), v = this.local[who], r = v.say(job);
        resolve(count({ pcm: r.pcm, rate: v.rate, ms: performance.now() - t0 }));
      });
    }
    return new Promise((resolve, reject) => {
      const id = this.nextId++;
      this.jobs.set(id, (m) => (m.failed ? reject(new Error(m.failed)) : resolve(count(m))));
      this.worker.postMessage({ type: 'say', id, who, s: job });
    });
  }

  // Start playing; returns the milliseconds until it is heard.
  play(a) {
    const ctx = this.ctx, buf = ctx.createBuffer(1, a.pcm.length, a.rate), ch = buf.getChannelData(0);
    for (let i = 0; i < a.pcm.length; i++) ch[i] = a.pcm[i] / 32768;
    const src = ctx.createBufferSource();
    src.buffer = buf;
    src.connect(this.out);
    src.onended = () => { if (this.playing === src) this.playing = null; };
    this.stop();
    src.start(ctx.currentTime + 0.03);
    this.playing = src;
    return 30 + (ctx.outputLatency || ctx.baseLatency || 0) * 1000;
  }

  // Cut what is playing (a poke, a switch).
  stop() {
    const src = this.playing;
    this.playing = null;
    if (src) {
      try { src.stop(); } catch (e) { /* not started yet */ }
      src.disconnect();
    }
  }
}
