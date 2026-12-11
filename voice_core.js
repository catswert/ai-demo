// The two voices: voice.wasm (src/voice_web.c: eSpeak NG for Him, sanoTTS
// e12nano for Emily, the boards' own sources) behind a small class.
// One Voice per character, as each board runs one voice.
//
// eSpeak NG reads its data files with fopen(); here they come from memory
// through the few system calls the module asks for (the boards do the same
// with a read-only file system, components/espeak_ng/espeak_romfs.c).
// Runs in a worker in the page and in Node for the tests.

const ROOT = 'espk/espeak-ng-data/';
const OK = 0, EBADF = 8, EINVAL = 28, ENOENT = 44, ENOTDIR = 54, EROFS = 69;
const FT_CHAR = 2, FT_DIR = 3, FT_FILE = 4;

// voice.pack: 'HVP1', u32 count, then per file u16 name length, name, u32 size, bytes.
export function unpack(bytes) {
  const dv = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength), files = {};
  if (String.fromCharCode(...bytes.subarray(0, 4)) !== 'HVP1') throw new Error('voice.pack: not a voice pack');
  let at = 8;
  for (let i = dv.getUint32(4, true); i > 0; i--) {
    const nl = dv.getUint16(at, true);
    const name = new TextDecoder().decode(bytes.subarray(at + 2, at + 2 + nl));
    const size = dv.getUint32(at + 2 + nl, true);
    at += 6 + nl;
    files[name] = bytes.subarray(at, at + size);
    at += size;
  }
  return files;
}

// The system calls, over a read-only set of files { 'espk/espeak-ng-data/phontab': bytes, ... }.
function system(files, state) {
  const fds = new Map();               // fd -> { path, dir, data, pos }
  let nextFd = 4;
  const mem = () => new DataView(state.memory.buffer);
  const u8 = () => new Uint8Array(state.memory.buffer);
  const str = (p, n) => new TextDecoder().decode(u8().subarray(p, p + n));
  const isDir = (path) => path === '' || Object.keys(files).some((f) => f.startsWith(path + '/'));
  const norm = (base, rel) => {
    const out = [];
    for (const part of (base + '/' + rel).split('/')) {
      if (part === '' || part === '.') continue;
      if (part === '..') out.pop();
      else out.push(part);
    }
    return out.join('/');
  };
  const children = (dir) => {
    const seen = new Map(), pre = dir ? dir + '/' : '';
    for (const f of Object.keys(files)) {
      if (!f.startsWith(pre)) continue;
      const rest = f.slice(pre.length), cut = rest.indexOf('/');
      seen.set(cut < 0 ? rest : rest.slice(0, cut), cut < 0 ? FT_FILE : FT_DIR);
    }
    return [...seen];
  };
  const filestat = (buf, type, size) => {
    const m = mem();
    for (let i = 0; i < 64; i += 8) m.setBigUint64(buf + i, 0n, true);
    m.setUint8(buf + 16, type);
    m.setBigUint64(buf + 24, 1n, true);
    m.setBigUint64(buf + 32, BigInt(size), true);
  };
  return {
    environ_sizes_get(count, size) { mem().setUint32(count, 0, true); mem().setUint32(size, 0, true); return OK; },
    environ_get() { return OK; },
    clock_time_get(id, precision, out) { mem().setBigUint64(out, BigInt(Math.round(performance.now() * 1e6)), true); return OK; },
    proc_exit(code) { throw new Error('voice module exited (' + code + ')'); },
    fd_prestat_get(fd, buf) {
      if (fd !== 3) return EBADF;
      mem().setUint8(buf, 0);
      mem().setUint32(buf + 4, 1, true);
      return OK;
    },
    fd_prestat_dir_name(fd, path, len) {
      if (fd !== 3) return EBADF;
      u8()[path] = 47;                 // "/"
      return OK;
    },
    fd_fdstat_get(fd, buf) {
      const f = fds.get(fd), m = mem();
      if (fd > 3 && !f) return EBADF;
      m.setUint8(buf, fd < 3 ? FT_CHAR : fd === 3 || f.dir ? FT_DIR : FT_FILE);
      m.setUint16(buf + 2, 0, true);
      m.setBigUint64(buf + 8, 0xFFFFFFFFFFFFFFFFn, true);
      m.setBigUint64(buf + 16, 0xFFFFFFFFFFFFFFFFn, true);
      return OK;
    },
    fd_fdstat_set_flags() { return OK; },
    path_open(dirfd, dirflags, path, pathLen, oflags, rightsBase, rightsInh, fdflags, out) {
      const base = dirfd === 3 ? '' : fds.get(dirfd) && fds.get(dirfd).dir ? fds.get(dirfd).path : null;
      if (base === null) return EBADF;
      const p = norm(base, str(path, pathLen));
      if (oflags & 9) return EROFS;                    // create, truncate
      if (files[p]) {
        if (oflags & 2) return ENOTDIR;                // asked for a directory
        fds.set(nextFd, { path: p, dir: false, data: files[p], pos: 0 });
      } else if (isDir(p)) {
        fds.set(nextFd, { path: p, dir: true });
      } else {
        return ENOENT;
      }
      mem().setUint32(out, nextFd++, true);
      return OK;
    },
    path_filestat_get(dirfd, flags, path, pathLen, buf) {
      const base = dirfd === 3 ? '' : fds.get(dirfd) && fds.get(dirfd).dir ? fds.get(dirfd).path : null;
      if (base === null) return EBADF;
      const p = norm(base, str(path, pathLen));
      if (files[p]) filestat(buf, FT_FILE, files[p].length);
      else if (isDir(p)) filestat(buf, FT_DIR, 0);
      else return ENOENT;
      return OK;
    },
    path_remove_directory() { return EROFS; },
    path_unlink_file() { return EROFS; },
    fd_close(fd) { return fds.delete(fd) || fd <= 3 ? OK : EBADF; },
    fd_seek(fd, offset, whence, out) {
      const f = fds.get(fd);
      if (!f || f.dir) return EBADF;
      const to = Number(offset) + (whence === 1 ? f.pos : whence === 2 ? f.data.length : 0);
      if (to < 0) return EINVAL;
      f.pos = to;
      mem().setBigUint64(out, BigInt(to), true);
      return OK;
    },
    fd_read(fd, iovs, n, out) {
      const f = fds.get(fd);
      if (!f || f.dir) return EBADF;
      let total = 0;
      for (let i = 0; i < n; i++) {
        const p = mem().getUint32(iovs + i * 8, true), len = mem().getUint32(iovs + i * 8 + 4, true);
        const k = Math.max(0, Math.min(len, f.data.length - f.pos));
        u8().set(f.data.subarray(f.pos, f.pos + k), p);
        f.pos += k;
        total += k;
        if (k < len) break;
      }
      mem().setUint32(out, total, true);
      return OK;
    },
    fd_write(fd, iovs, n, out) {       // eSpeak NG's own messages (stdout, stderr): kept for the log
      let total = 0;
      for (let i = 0; i < n; i++) {
        const p = mem().getUint32(iovs + i * 8, true), len = mem().getUint32(iovs + i * 8 + 4, true);
        state.log += str(p, len);
        total += len;
      }
      if (state.log.length > 4000) state.log = state.log.slice(-2000);
      mem().setUint32(out, total, true);
      return OK;
    },
    fd_readdir(fd, buf, bufLen, cookie, out) {
      const f = fds.get(fd);
      if (!f || !f.dir) return EBADF;
      const list = children(f.path), enc = new TextEncoder();
      let at = 0;
      for (let i = Number(cookie); i < list.length && at < bufLen; i++) {
        const name = enc.encode(list[i][0]), ent = new Uint8Array(24 + name.length), dv = new DataView(ent.buffer);
        dv.setBigUint64(0, BigInt(i + 1), true);
        dv.setBigUint64(8, BigInt(i + 1), true);
        dv.setUint32(16, name.length, true);
        dv.setUint8(20, list[i][1]);
        ent.set(name, 24);
        const k = Math.min(ent.length, bufLen - at);
        u8().set(ent.subarray(0, k), buf + at);
        at += k;
      }
      mem().setUint32(out, at, true);
      return OK;
    },
  };
}

export const HIM = 0, EMILY = 1;

export class Voice {
  // module: the compiled voice.wasm; who: HIM or EMILY; pack: unpack(voice.pack)
  constructor(module, who, pack) {
    const files = {};
    for (const name of ['phontab', 'phonindex', 'phondata', 'intonations', 'en_dict', 'lang/gmw/en-US']) files[ROOT + name] = pack[name];
    if (who === HIM) files[ROOT + 'voices/!v/him_rasp'] = pack['voices/!v/him_rasp'];
    this.state = { memory: null, log: '' };
    const x = new WebAssembly.Instance(module, { wasi_snapshot_preview1: system(files, this.state) }).exports;
    this.x = x;
    this.state.memory = x.memory;
    this.who = who;
    x._initialize();
    let rc;
    if (who === HIM) {
      rc = x.voice_init_him();
    } else {
      const put = (bytes) => {
        const p = x.voice_alloc(bytes.length);
        if (!p) throw new Error('voice: out of memory');
        new Uint8Array(x.memory.buffer, p, bytes.length).set(bytes);
        return p;
      };
      rc = x.voice_init_emily(put(pack['front_q8.bin']), put(pack['model_q8.bin']));
    }
    if (rc) throw new Error((who === HIM ? 'eSpeak NG' : 'sanoTTS') + ' did not start (' + rc + ') ' + this.state.log);
    this.rate = x.voice_rate();
  }

  // One sentence (as engine.js's Brain.sentence() gives it) to audio:
  // { pcm: Int16Array (mono, this.rate), peak, limited }.
  say(s) {
    const x = this.x, n = Math.min(s.text.length, x.voice_text_cap() - 1);
    const buf = new Uint8Array(x.memory.buffer, x.voice_text_buf(), n);
    for (let i = 0; i < n; i++) buf[i] = s.text.charCodeAt(i);
    const samples = x.voice_say(n, s.mood, s.shoutMask >>> 0, s.words);
    const pcm = new Int16Array(x.memory.buffer, x.voice_pcm(), samples).slice();
    return { pcm, peak: x.voice_peak(), limited: x.voice_limited() };
  }
}

// In the page: fetch voice.wasm and voice.pack (next to this file) and start both voices.
export async function loadVoices() {
  const get = async (name) => {
    const res = await fetch(new URL(name, import.meta.url));
    if (!res.ok) throw new Error(name + ': ' + res.status);
    return new Uint8Array(await res.arrayBuffer());
  };
  const [wasm, packed] = await Promise.all([get('voice.wasm'), get('voice.pack')]);
  const module = await WebAssembly.compile(wasm), pack = unpack(packed);
  return [new Voice(module, HIM, pack), new Voice(module, EMILY, pack)];
}
