// The screen of the web demo: what firmware/him/main/ui.c and voice.c do on
// a tower, for a phone. The face shows the mood of the sentence being
// spoken, the last three sentences sit under it with the newest brightest,
// a tap on the face is a poke. There is no voice here, so a sentence is
// "spoken" by showing it word by word at about speaking pace.
// Every word on screen is sampled from the models at run time.
import { Brain, Towers, simdSupported, TOK } from './engine.js';

const $ = (id) => document.getElementById(id);
const NAME = ['him', 'emily'];
const LINES = 3;                       // ui.c: lines of speech kept on screen
const GAP_MS = 220, LINE_GAP_MS = 700; // voice.c: silence after a sentence, after a line
const FLASH_MS = 160, MARK_MS = 700;   // ui.c
const FACE_W = 64, FACE_H = 80, FACE_BYTES = 1280;

const towers = new Towers();
const view = { him: [], emily: [], duo: [] };   // lines on screen, per view
let mode = 'him';
let speech = null;                     // the sentence being shown: { s, words, i, nextAt, mouthUntil, line }
let gapUntil = 0, flashUntil = 0;
let faces = null;
const tokenLog = [];
let tokensOpen = false, tokensDirty = false, linesDirty = true;
const rate = { ms: 0, n: 0 };
const loadPct = [0, 0];

// ---- faces ----
const faceBtn = [$('face-him'), $('face-emily')];
const faceCanvas = faceBtn.map((b) => b.querySelector('canvas'));
const faceCtx = faceCanvas.map((c) => c.getContext('2d'));
const face = [0, 1].map(() => ({ mood: 0, open: false, markUntil: 0, markX: 0, markY: 0, drawn: '' }));

// the anger mark, from ui.c
const MARK = [
  '....##...##....', '....##...##....', '....##...##....', '...###...###...', '#####.....#####',
  '####.......####', '...............', '...............', '......###......', '.....#####.....',
  '....###.###....', '...###...###...', '..###.....###..', '..##.......##..',
];
const MARK_W = 15, MARK_H = 14;
const markFill = (x, y) => x >= 0 && y >= 0 && x < MARK_W && y < MARK_H && MARK[y][x] === '#';
function markAt(x, y) {                // 2 = the mark, 1 = its edge, 0 = not covered
  if (x < -1 || y < -1 || x > MARK_W || y > MARK_H) return 0;
  if (markFill(x, y)) return 2;
  for (let dy = -1; dy <= 1; dy++) for (let dx = -1; dx <= 1; dx++) if (markFill(x + dx, y + dy)) return 1;
  return 0;
}

// mood token -> picture index (faces_data.h: Him grumpy, rage, sulk, smug, shock; Emily bright, fond, scared, annoyed, shock)
function moodIndex(who, tok) {
  if (tok === TOK.SHOCK) return 4;
  if (who === 0 && tok >= TOK.GRUMPY && tok <= TOK.SMUG) return tok - TOK.GRUMPY;
  if (who === 1 && tok >= TOK.BRIGHT && tok <= TOK.ANNOYED) return tok - TOK.BRIGHT;
  return -1;
}

function drawFace(who, t) {
  if (!faces) return;
  const f = face[who], mark = t < f.markUntil;
  const key = f.mood + (f.open ? 'o' : 'c') + (mark ? f.markX + ',' + f.markY : '');
  if (key === f.drawn) return;
  f.drawn = key;
  const bits = faces.subarray(24 + ((who * 5 + f.mood) * 2 + (f.open ? 1 : 0)) * FACE_BYTES);
  const img = faceCtx[who].createImageData(FACE_W, FACE_H), d = img.data;
  for (let y = 0; y < FACE_H; y++) {
    for (let x = 0; x < FACE_W; x++) {
      const m = mark ? markAt(x - f.markX, y - f.markY) : 0;
      const p = y * FACE_W + x;
      const shade = m === 2 ? 3 : m === 1 ? 0 : (bits[p >> 2] >> ((p & 3) * 2)) & 3;
      const c = who * 12 + shade * 3;
      d[p * 4] = faces[c];
      d[p * 4 + 1] = faces[c + 1];
      d[p * 4 + 2] = faces[c + 2];
      d[p * 4 + 3] = shade === 0 && m === 0 ? 0 : 255;   // shade 0 is the screen's own background
    }
  }
  faceCtx[who].putImageData(img, 0, 0);
}

// The face as large as fits, each face pixel a whole number of screen pixels.
function layout() {
  const tower = $('tower'), dpr = window.devicePixelRatio || 1;
  const w = tower.clientWidth - 36, h = tower.clientHeight;
  const duo = mode === 'duo';
  const target = duo ? Math.min((w - 14) / 2, h * 0.27 * FACE_W / FACE_H) : Math.min(w, h * 0.45 * FACE_W / FACE_H);
  const px = Math.max(1, Math.floor(target * dpr / FACE_W)) / dpr;
  for (const c of faceCanvas) {
    c.style.width = FACE_W * px + 'px';
    c.style.height = FACE_H * px + 'px';
  }
  linesDirty = true;
}

// ---- the lines under the face ----
function renderLines() {
  const box = $('lines'), L = view[mode];
  linesDirty = false;
  if ($('wait')) return;
  box.replaceChildren(...L.map((l, i) => {
    const p = document.createElement('p');
    p.className = 'line ' + NAME[l.who] + (i === L.length - 1 ? ' newest' : '');
    p.textContent = l.text;
    return p;
  }));
  // More than fits under the face: the oldest lines go, the newest always shows.
  for (let i = 0; i < L.length - 1 && box.scrollHeight > box.clientHeight + 1; i++) box.children[i].style.display = 'none';
}

function wordMs(w) {                   // about speaking pace
  let ms = 150 + 34 * w.replace(/[^A-Za-z']/g, '').length;
  if (/[,]$/.test(w)) ms += 160;
  if (/[.!?]$/.test(w)) ms += 80;
  return ms;
}

function cutSpeech(t) {                // interrupted in mid-sentence, as the board cuts the audio
  if (speech && speech.i < speech.words.length) {
    speech.line.text += '—';
    linesDirty = true;
  }
  speech = null;
  gapUntil = t + GAP_MS;
  for (const f of face) f.open = false;
}

function tickSpeech(t) {
  if (!speech) {
    if (t < gapUntil) return;
    const s = towers.take();
    if (!s) return;
    const L = view[mode], line = { who: s.who, text: '' };
    L.push(line);
    if (L.length > LINES) L.shift();
    speech = { s, words: s.text.split(' '), i: 0, nextAt: t, mouthUntil: 0, line };
    const m = moodIndex(s.who, s.mood);
    if (m >= 0) face[s.who].mood = m;
    if (mode === 'duo') faceBtn.forEach((b, w) => b.classList.toggle('listening', w !== s.who));
  }
  // By the clock, not by the frame: the pace is the same at any frame rate.
  const sp = speech;
  if (t - sp.nextAt > 1500) sp.nextAt = t;          // the page was in the background: carry on from now
  while (speech && t >= sp.nextAt) {
    if (sp.i < sp.words.length) {
      const w = sp.words[sp.i++], ms = wordMs(w);
      sp.line.text += (sp.line.text ? ' ' : '') + w;
      sp.mouthUntil = sp.nextAt + ms * 0.62;
      sp.nextAt += ms;
      linesDirty = true;
    } else {
      gapUntil = sp.nextAt + (sp.s.endRecord || sp.s.endTurn ? LINE_GAP_MS : GAP_MS);
      speech = null;
    }
  }
  for (const w of [0, 1]) face[w].open = !!speech && speech.s.who === w && t < speech.mouthUntil;
}

// ---- poke and mode ----
function poke(who, x, y) {
  const t = performance.now();
  if (!towers.ready() || (mode !== 'duo' && who !== (mode === 'emily' ? 1 : 0))) return;
  cutSpeech(t);
  towers.poke(who, t);
  flashUntil = t + FLASH_MS;
  $('tower').classList.add('flash');
  const f = face[who];
  f.markX = Math.max(1, Math.min(FACE_W - MARK_W - 1, Math.round(x - MARK_W / 2)));
  f.markY = Math.max(1, Math.min(FACE_H - MARK_H - 1, Math.round(y - MARK_H / 2)));
  f.markUntil = t + MARK_MS;
  if (navigator.vibrate) navigator.vibrate(25);
}

function setMode(next) {
  const t = performance.now();
  if (next === mode || !towers.ready(next)) return;
  cutSpeech(t);
  if (next === 'duo') view.duo = [];
  towers.setMode(next, t);
  mode = next;
  document.body.dataset.mode = mode;
  document.querySelector('meta[name="theme-color"]').content = mode === 'emily' ? '#261F0A' : '#0C2413';
  for (const w of [0, 1]) {
    const on = mode === 'duo' || mode === NAME[w];
    faceBtn[w].hidden = !on;
    faceBtn[w].classList.remove('listening');
    $('poke-' + NAME[w]).hidden = !on;
  }
  for (const b of document.querySelectorAll('#modes button')) b.setAttribute('aria-pressed', String(b.dataset.mode === mode));
  layout();
}

faceBtn.forEach((b, who) => b.addEventListener('pointerdown', (e) => {
  const r = faceCanvas[who].getBoundingClientRect();
  poke(who, (e.clientX - r.left) / r.width * FACE_W, (e.clientY - r.top) / r.height * FACE_H);
}));
faceBtn.forEach((b, who) => b.addEventListener('keydown', (e) => {
  if (e.key === 'Enter' || e.key === ' ') { e.preventDefault(); poke(who, 44, 14); }
}));
for (const who of [0, 1]) $('poke-' + NAME[who]).addEventListener('click', () => poke(who, 44, 14));
for (const b of document.querySelectorAll('#modes button')) b.addEventListener('click', () => setMode(b.dataset.mode));
window.addEventListener('resize', layout);

// ---- status line and token view ----
towers.onToken = (who, tok, flags) => {
  if (flags & 32) return;              // the other one's line being fed in: already shown as that one's own
  tokenLog.push({ who, tok, fed: !!(flags & 16) });
  if (tokenLog.length > 48) tokenLog.shift();
  tokensDirty = true;
};

function renderTokens() {
  tokensDirty = false;
  $('tokens').replaceChildren(...tokenLog.map((k) => {
    const s = document.createElement('span');
    s.className = NAME[k.who] + (k.fed ? ' fed' : '');
    s.textContent = towers.brain[k.who].tokenText(k.tok);
    return s;
  }));
}

function renderStatus() {
  const r = towers.takeRate();
  rate.ms += r.ms;
  rate.n += r.tokens;
  if (rate.n > 800) { rate.ms /= 2; rate.n /= 2; }
  const b = towers.brain[0] || towers.brain[1];
  const parts = [];
  if (b) parts.push((b.params / 1e6).toFixed(2) + 'M parameters each, int8');
  if (rate.n >= 40 && rate.ms > 0) parts.push(Math.round(rate.n * 1000 / rate.ms).toLocaleString('en-US') + ' tokens/s here');
  if (b && !b.simd) parts.push('no SIMD');
  const el = $('status');
  el.firstChild.textContent = parts.join(' · ') || 'starting';
}

{
  const el = $('status'), btn = document.createElement('button');
  el.textContent = 'starting';
  btn.textContent = 'show tokens';
  btn.addEventListener('click', () => {
    tokensOpen = !tokensOpen;
    $('tokens').hidden = !tokensOpen;
    btn.textContent = tokensOpen ? 'hide tokens' : 'show tokens';
    tokensDirty = true;
    linesDirty = true;
  });
  el.append(btn);
}

// ---- loading ----
async function fetchBytes(url, onProgress) {
  const res = await fetch(url);
  if (!res.ok) throw new Error(url + ': ' + res.status);
  const total = Number(res.headers.get('content-length')) || 0;
  if (!res.body || !onProgress) return new Uint8Array(await res.arrayBuffer());
  const reader = res.body.getReader(), chunks = [];
  let n = 0;
  for (;;) {
    const { done, value } = await reader.read();
    if (done) break;
    chunks.push(value);
    n += value.length;
    if (total) onProgress(Math.min(99, Math.round(n * 100 / total)));
  }
  const out = new Uint8Array(n);
  let at = 0;
  for (const c of chunks) { out.set(c, at); at += c.length; }
  return out;
}

function modeButton(m) { return document.querySelector('#modes button[data-mode="' + m + '"]'); }

async function main() {
  const seeds = crypto.getRandomValues(new Uint32Array(2));
  layout();
  requestAnimationFrame(onFrame);
  // Some browsers hand out animation frames rarely (a covered window, a
  // power-saving mode). The page is still on screen then, so keep time with
  // a timer; a tab in the background gets neither and rests.
  setInterval(() => { if (!document.hidden && performance.now() - lastFrame > 120) frame(); }, 60);
  faces = await fetchBytes('faces.bin');
  face.forEach((f) => { f.drawn = ''; });
  const wasm = await WebAssembly.compile(await fetchBytes(simdSupported() ? 'him_simd.wasm' : 'him.wasm'));

  const him = await fetchBytes('him.bin', (p) => { if ($('wait')) $('wait').textContent = 'Loading his model… ' + p + '%'; });
  towers.setBrain(0, new Brain(wasm).open(him, seeds[0]));
  $('wait').remove();
  linesDirty = true;

  const emily = await fetchBytes('emily.bin', (p) => { modeButton('emily').textContent = 'Emily ' + p + '%'; });
  towers.setBrain(1, new Brain(wasm).open(emily, seeds[1]));
  modeButton('emily').textContent = 'Emily';
  modeButton('emily').disabled = false;
  modeButton('duo').disabled = false;
}

let lastStatus = 0, lastFrame = 0;
function onFrame() {
  frame();
  requestAnimationFrame(onFrame);
}
function frame() {
  const t = performance.now();
  lastFrame = t;
  if (towers.ready()) {
    towers.pump(t, 6);
    tickSpeech(t);
  }
  if (flashUntil && t >= flashUntil) {
    flashUntil = 0;
    $('tower').classList.remove('flash');
  }
  for (const w of [0, 1]) if (!faceBtn[w].hidden) drawFace(w, t);
  if (linesDirty) renderLines();
  if (tokensOpen && tokensDirty) renderTokens();
  if (t - lastStatus > 1000) {
    lastStatus = t;
    renderStatus();
  }
}

main().catch((e) => {
  const el = $('wait') || $('lines').appendChild(Object.assign(document.createElement('p'), { className: 'wait' }));
  el.textContent = 'Could not start: ' + e.message;
});
