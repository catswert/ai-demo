// The two towers, without the screen: loads the WebAssembly build of the
// device's C code (web_demo/src/him_web.c + model/c + firmware him_text.c)
// and does what firmware/him/main/app_main.c and him_link.c do around it:
// which tower is generating, the queue of sentences waiting to be spoken,
// pokes, and the plug that makes the two take turns.
// No DOM in this file, so tests/verify.mjs can run it in Node.

export const TOK = {
  NL: 3, GRUMPY: 8, RAGE: 9, SULK: 10, SMUG: 11, SHOCK: 12,
  BOOT: 15, POKE: 16, IGNORED: 17, OTHERPOKE: 18,
  RANT: 22, SHIFT: 23, ESCALATE: 24, CALM: 25, QUIET: 26,
  SOLO: 30, DUO: 31, LINK: 32, UNLINK: 33, EOT: 34,
  BRIGHT: 36, FOND: 37, SCARED: 38, ANNOYED: 39,
};

export const SENTENCES_AHEAD = 3;      // brain.c: sentences generated ahead of the voice

// WebAssembly SIMD support, tested with a tiny module that uses a v128 op.
export function simdSupported() {
  try {
    return WebAssembly.validate(new Uint8Array([
      0, 97, 115, 109, 1, 0, 0, 0, 1, 5, 1, 96, 0, 1, 123, 3, 2, 1, 0, 10, 10, 1, 8, 0,
      65, 0, 253, 15, 253, 98, 11,
    ]));
  } catch (e) {
    return false;
  }
}

// One tower's brain: one instance of the WebAssembly module with one model.bin.
export class Brain {
  constructor(wasmModule) {
    this.x = new WebAssembly.Instance(wasmModule, {}).exports;
    this.x._initialize();
    this.stepMs = 0;                   // time spent inside the model
    this.steps = 0;
  }

  // modelBytes: Uint8Array of a whole model.bin. Throws if it does not open.
  open(modelBytes, seed) {
    const x = this.x, n = modelBytes.length;
    const p = x.web_alloc(n);
    if (!p) throw new Error('out of memory');
    new Uint8Array(x.memory.buffer, p, n).set(modelBytes);
    const rc = x.web_open(p, n, seed >>> 0);
    if (rc) throw new Error('model.bin did not open (code ' + rc + ')');
    this.who = x.web_character();      // 0 Him, 1 Emily
    this.params = x.web_params();
    this.width = x.web_width();
    this.layers = x.web_layers();
    this.vocab = x.web_vocab();
    this.simd = !!x.web_simd();
    this.bytes = n;
    return this;
  }

  step(room, nowMs) {
    const t0 = performance.now();
    const f = this.x.web_step(room ? 1 : 0, nowMs >>> 0);
    if (f) {
      this.stepMs += performance.now() - t0;
      this.steps++;
    }
    return f;
  }

  reset(duo, myTurn, event, nowMs) { this.x.web_reset(duo ? 1 : 0, myTurn ? 1 : 0, event | 0, nowMs >>> 0); }

  sentence() {
    const x = this.x, n = x.web_sent_len();
    const b = new Uint8Array(x.memory.buffer, x.web_sent_text(), n);
    let text = '';
    for (let i = 0; i < n; i++) text += String.fromCharCode(b[i]);
    const fl = x.web_sent_flags();
    return {
      who: this.who, text, mood: x.web_sent_mood(), words: x.web_sent_words(),
      shoutMask: x.web_sent_shout_mask() >>> 0, yell: x.web_sent_yell(),
      endRecord: !!(fl & 1), endTurn: !!(fl & 4),
    };
  }

  line() {
    const x = this.x, n = x.web_line_n();
    return { tokens: new Uint16Array(x.memory.buffer, x.web_line(), n).slice(), eot: !!x.web_line_eot() };
  }

  hear(line) {
    const x = this.x;
    new Uint16Array(x.memory.buffer, x.web_hear_buf(), line.tokens.length).set(line.tokens);
    return x.web_hear(line.tokens.length, line.eot ? 1 : 0);
  }

  tokenText(id) {
    const b = new Uint8Array(this.x.memory.buffer, this.x.web_token_text(id), 48);
    let s = '';
    for (let i = 0; i < 48 && b[i]; i++) s += String.fromCharCode(b[i]);
    return s;
  }

  get lastToken() { return this.x.web_last_token(); }
  get tokens() { return this.x.web_tokens(); }
}

// Both towers and the plug. mode: 'him' | 'emily' (that tower alone, the
// other one waits) or 'duo' (the plug is in: they take turns).
export class Towers {
  // brains: [Him, Emily] (either may be null until its model has loaded)
  constructor(rand = Math.random) {
    this.brain = [null, null];
    this.rand = rand;
    this.mode = 'him';
    this.queue = { him: [], emily: [], duo: [] };   // sentences waiting to be spoken
    this.onToken = null;               // (who, tokenId, flags) for the token view
    this.recentMs = 0;                 // model time and tokens since takeRate()
    this.recentTokens = 0;
  }

  setBrain(who, brain) { this.brain[who] = brain; }
  ready(mode = this.mode) {
    if (mode === 'duo') return !!(this.brain[0] && this.brain[1]);
    return !!this.brain[mode === 'emily' ? 1 : 0];
  }

  // Switch the view. Into 'duo' = the plug goes in: both stop, one of them
  // (picked at random, as Him's board does) speaks first, each one's first
  // line carries <LINK>. Out of 'duo' = the plug comes out: both carry on
  // alone, each one's next line carrying <UNLINK>.
  setMode(mode, now) {
    if (mode === this.mode) return;
    const was = this.mode;
    this.mode = mode;
    if (mode === 'duo') {
      const first = this.rand() < 0.5 ? 0 : 1;
      this.queue.him = [];
      this.queue.emily = [];
      this.queue.duo = [];
      for (const w of [0, 1]) this.brain[w].reset(true, w === first, TOK.LINK, now);
    } else if (was === 'duo') {
      this.queue.duo = [];
      for (const w of [0, 1]) if (this.brain[w]) this.brain[w].reset(false, false, TOK.UNLINK, now);
    }
  }

  // A tap on a face. Alone: that tower drops what it was saying and reacts.
  // Together: both stop, the tapped one reacts first (<POKE>), the other
  // answers (<OTHERPOKE>).
  poke(who, now) {
    if (this.mode === 'duo') {
      this.queue.duo = [];
      this.brain[who].reset(true, true, TOK.POKE, now);
      this.brain[1 - who].reset(true, false, TOK.OTHERPOKE, now);
    } else {
      this.queue[who ? 'emily' : 'him'] = [];
      this.brain[who].reset(false, true, TOK.POKE, now);
    }
  }

  // Generate for up to budgetMs, staying at most SENTENCES_AHEAD sentences
  // ahead of what has been spoken. Returns true if any token was made.
  pump(now, budgetMs) {
    if (!this.ready()) return false;
    const t0 = performance.now();
    const active = this.mode === 'duo' ? [0, 1] : [this.mode === 'emily' ? 1 : 0];
    const q = this.queue[this.mode];
    let any = false;
    for (;;) {
      let did = false;
      for (const w of active) {
        const b = this.brain[w];
        let waiting = 0;
        for (const s of q) if (s.who === w) waiting++;
        const ms0 = b.stepMs;
        const f = b.step(waiting < SENTENCES_AHEAD, now);
        if (!f) continue;
        did = any = true;
        this.recentMs += b.stepMs - ms0;
        this.recentTokens++;
        if (this.onToken) this.onToken(w, b.lastToken, f);
        if (f & 2) {
          const s = b.sentence();
          if (s.text) q.push(s);       // the voice only speaks sentences with text
        }
        if ((f & 4) && this.mode === 'duo') this.brain[1 - w].hear(b.line());
      }
      if (!did || performance.now() - t0 >= budgetMs) break;
    }
    return any;
  }

  // The next sentence to speak, or null.
  take() { return this.queue[this.mode].shift() || null; }

  // Model time (ms) and tokens since the last call.
  takeRate() {
    const r = { ms: this.recentMs, tokens: this.recentTokens };
    this.recentMs = 0;
    this.recentTokens = 0;
    return r;
  }
}
