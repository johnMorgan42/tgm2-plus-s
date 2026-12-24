/* Sound samples for the Saturn.

   The arcade's OPL4 plays samples out of a 4 MB ROM; the Saturn has 512 KB of sound memory. So that is divided into
     resident  short effects, always there (SND.BIN)
     rings     four buffers in which src/sound.c unpacks the longer effects while they play
     song      the samples of the current song (MUS0.BIN - MUS7.BIN), read from the disc when the song starts
   The longer effects are 4-bit IMA ADPCM, high half of a byte first, step index 0 at the start. They wait in three gaps in
   high work RAM (FXA.BIN - FXC.BIN; the last one ends at FXC_END, so its start depends on its size).

   SNDDIR.BIN: ten sets (resident, packed, song 0-7), each a u32 count then room for 21 entries of 12 bytes:
     u8 wave number, u8 flags (1: 8-bit samples), u16 length, u16 loop start, u16 rate (0x4000: unchanged on an OPL4 at its usual clock),
     u32 address in sound memory. For the packed ones: in high work RAM, and the first sample instead of a loop start

   Only + - * / are used on fractions, because every browser gives exactly the same result for those. */
'use strict';
if (typeof module !== 'undefined') Object.assign(globalThis, require('./rom.js'));
const CLOCK = 57.272727 / 2 / 33.8688;                           // the board runs its OPL4 slower than usual: 37,287 samples a second, not 44,100
const RINGS = 4, STRIDE = 8192 + 4, RING_AT = 0x80000 - RINGS * STRIDE;               // src/sound.c
const RESIDENT = [0, 2, 3, 4, 5, 6, 7, 8, 12, 13, 16, 18, 20, 25, 27, 29, 30, 32, 33, 34];     // effects that often sound during play, all short
const GAPS = [[0x060B2000, 0x060CC000], [0x060E6000, 0x06100000], [0x06054000, 0x0605B000]];   // src/hw.h
const NSFX = 41, NSONG = 8;

const near = v => { const f = Math.floor(v), d = v - f; return d > .5 || (d === .5 && f % 2) ? f + 1 : f; };     // halves go to the even number
/* cosine and sine of 2 pi a / n for whole a and n, from their series */
function turn(a, n) {
  a %= n; const q = Math.floor(4 * a / n), x = (4 * a - q * n) / n * 1.5707963267948966, y = x * x; let c = 1, s = 1;
  for (let k = 20; k > 0; k -= 2) { c = 1 - c * y / (k * (k - 1)); s = 1 - s * y / (k * (k + 1)); }
  s *= x; return [[c, s], [-s, c], [-c, -s], [s, -c]][q];
}
function fft(re, im) {                                           // length: a power of two
  const n = re.length;
  for (let i = 1, j = 0; i < n; i++) { let b = n >> 1; for (; j & b; b >>= 1) j ^= b; j ^= b; if (i < j) { [re[i], re[j]] = [re[j], re[i]]; [im[i], im[j]] = [im[j], im[i]]; } }
  const t = twiddles(n);
  for (let len = 2; len <= n; len *= 2) for (let k = 0, h = len / 2, step = n / len; k < h; k++) {
    const c = t.c[k * step], s = -t.s[k * step];
    for (let i = k; i < n; i += len) { const j = i + h, x = re[j] * c - im[j] * s, y = re[j] * s + im[j] * c; re[j] = re[i] - x; im[j] = im[i] - y; re[i] += x; im[i] += y; }
  }
}
const kept = new Map();
function twiddles(n) {
  let t = kept.get(n); if (t) return t; t = { c: new Float64Array(n / 2), s: new Float64Array(n / 2) };
  for (let k = 0; k < n / 2; k++) [t.c[k], t.s[k]] = turn(k, n); kept.set(n, t); return t;
}
/* Fourier transform of any length (Bluestein): sum of (re + i im)[j] e^(-2 pi i j k / n) */
function dft(re, im) {
  const n = re.length; let m = 1; while (m < 2 * n) m *= 2;
  const wr = new Float64Array(n), wi = new Float64Array(n), ar = new Float64Array(m), ai = new Float64Array(m), br = new Float64Array(m), bi = new Float64Array(m);
  for (let k = 0; k < n; k++) { [wr[k], wi[k]] = turn(k * k % (2 * n), 2 * n); ar[k] = re[k] * wr[k] + im[k] * wi[k]; ai[k] = im[k] * wr[k] - re[k] * wi[k]; br[k] = wr[k]; bi[k] = wi[k]; if (k) { br[m - k] = wr[k]; bi[m - k] = wi[k]; } }
  fft(ar, ai); fft(br, bi);
  for (let k = 0; k < m; k++) { const x = ar[k] * br[k] - ai[k] * bi[k]; ai[k] = -(ar[k] * bi[k] + ai[k] * br[k]); ar[k] = x; }
  fft(ar, ai); const or = new Float64Array(n), oi = new Float64Array(n);
  for (let k = 0; k < n; k++) { const x = ar[k] / m, y = -ai[k] / m; or[k] = x * wr[k] + y * wi[k]; oi[k] = y * wr[k] - x * wi[k]; }
  return [or, oi];
}
/* y with k samples instead of its own number, through its spectrum */
function resize(y, k) {
  const n = y.length, [fr, fi] = dft(y, new Float64Array(n)), gr = new Float64Array(k), gi = new Float64Array(k), c = Math.min(n >> 1, k >> 1);
  gr[0] = fr[0];
  for (let i = 1; i <= c; i++) {
    if (2 * i === k) { gr[i] = fr[i]; continue; }                // the middle one counts once, and only its real part
    gr[i] = fr[i]; gi[i] = -fi[i]; gr[k - i] = fr[i]; gi[k - i] = fi[i];
  }
  const [r] = dft(gr, gi); for (let i = 0; i < k; i++) r[i] /= n; return r;             // turned round, so forwards again
}

function makeSounds({ prog: P, sound: R }) {
  const B = get32(P, 0x40034), waves = new Map();                // sound tables: programs, drums (+100), effects (+300), songs (+F00)
  /* samples as numbers up to 1, loop start, and how much of the spectrum is in use */
  function wave(w) {
    if (waves.has(w)) return waves.get(w);
    const h = w * 12, eight = R[h] >> 6 === 0, at = (R[h] & 63) << 16 | R[h + 1] << 8 | R[h + 2], n = 0x10000 - (R[h + 5] << 8 | R[h + 6]), x = new Float64Array(n);
    for (let i = 0; i < n; i++) x[i] = eight ? (R[at + i] << 24 >> 24) / 128 : (get16(R, at + 2 * i) << 16 >> 16) / 32768;
    const y = x.map((v, i) => v * (.5 - .5 * turn(i, n - 1)[0])), [re, im] = dft(y, new Float64Array(n)), e = new Float64Array((n >> 1) + 1); let sum = 0, part = 0, i = 0;
    for (let k = 0; k < e.length; k++) sum += e[k] = re[k] * re[k] + im[k] * im[k];
    while (i < e.length && (part += e[i]) / sum < .999) i++;
    const r = { x, loop: get16(R, h + 3), eight, used: i / e.length, made: new Map() }; waves.set(w, r); return r;
  }
  /* Length, loop start and true ratio of a wave at another rate, and how to make it. A loop keeps a whole number of samples, so it still closes. */
  function plan({ x, loop, made }, ratio) {
    const n = x.length, l = n - loop, once = f => { if (!made.has(ratio)) made.set(ratio, f()); return made.get(ratio); };
    if (l < 100) {                                               // not a tone: it plays once and then rests on its last samples
      const q = 64, m = near(ratio * q), size = Math.ceil((n + 2 * q) / q) * q, r = m / q, len = Math.trunc(n * r);
      return { len, loop: len - 2, r, make: () => once(() => {
        const y = new Float64Array(size), step = 1 / (size - n - 1); y.set(x);
        for (let i = n; i < size; i++) y[i] = x[n - 1] * (i === size - 1 ? 0 : 1 - (i - n) * step);     // fade the padding so that the ends meet
        return resize(y, size / q * m).slice(0, len);
      }) };
    }
    const m = near(l * ratio), reps = Math.ceil(loop / l) + 3, size = Math.floor((l + n + reps * l) / l) * l, start = Math.ceil(loop * m / l);
    return { len: start + m, loop: start, r: m / l, make: () => once(() => {
      const y = new Float64Array(size); for (let i = l; i < size; i++) y[i] = i - l < n ? x[i - l] : x[loop + (i - l - n) % l];
      return resize(y, size / l * m).slice(m, m + start + m);
    }) };
  }
  const whole = w => ({ len: w.x.length, loop: w.loop, r: 1, make: () => w.x });
  /* wave numbers a song uses */
  function song(s) {
    const use = new Set();
    for (let i = 0; i < 16; i++) {
      let a = get32(P, B + 0xF00 + s * 64 + i * 4), prog = 0;
      while (a) {
        const b = P[a++], k = b & 0xF0; if (b < 0x80) continue;
        if (k === 0x80) { use.add(b === 0x89 ? get16(P, B + 0x100 + P[a] * 4) : get16(P, B + prog * 2)); a += 2; }
        else if (k === 0x90 || b === 0xD0) a++; else if (k === 0xC0) prog = P[a++]; else if (b === 0xD3 || k === 0xB0) break;
      }
    }
    use.delete(0xFFFF); return [...use].sort((a, b) => a - b);
  }
  const entry = (w, flags, len, loop, r, at) => { const e = new Uint8Array(12); e[0] = w; e[1] = flags; put16(e, 2, len); put16(e, 4, loop); put16(e, 6, near(r * CLOCK * 0x4000)); put32(e, 8, at); return e; };

  /* the longer effects, at the best quality that fits the gaps: entries, one file per gap */
  function packEffects(list) {
    for (let i = 0; i < 14; i++) {
      const keep = 1.2 - i * .05, items = list.map(w => { const v = wave(w), r = Math.min(1, v.used * keep), p = r < .95 ? plan(v, r) : whole(v); return { w, p, bytes: Math.ceil(p.len / 8) * 4 }; });
      const files = GAPS.map(() => []), size = [0, 0, 0], where = new Map(); let fit = true;
      for (const it of [...items].sort((a, b) => b.bytes - a.bytes)) {
        let g = -1; const left = k => GAPS[k][1] - GAPS[k][0] - size[k]; for (let k = 0; k < 3; k++) if (left(k) >= it.bytes && (g < 0 || left(k) < left(g))) g = k;
        if (g < 0) { fit = false; break; } where.set(it.w, [g, size[g]]); files[g].push(it); size[g] += it.bytes;
      }
      if (!fit) continue;
      const whole2 = Math.ceil(size[2] / 2048) * 2048, base = [GAPS[0][0], GAPS[1][0], GAPS[2][1] - whole2], first = new Map();
      const out = files.map((f, g) => join([...f.map(it => { const [v, d] = adpcm(it.p.make()); first.set(it.w, v); return d; }), new Uint8Array(g === 2 ? whole2 - size[2] : 0)]));
      return [items.map(({ w, p }) => entry(w, 0, p.len, first.get(w) & 0xFFFF, p.r, base[where.get(w)[0]] + where.get(w)[1])), out];
    }
    throw new Error('the longer effects do not fit');
  }
  /* entries and data for samples that stay in sound memory; 16 bits where there is room, tones first */
  function packWaves(list, base, room, cap = 1, spare = 1) {
    const items = list.map(w => { const v = wave(w), tone = v.x.length - v.loop >= 100, r = Math.max(.125, Math.min(cap, 1, v.used * (tone ? 2 : 1.2) * spare)); return { w, p: r < .85 ? plan(v, r) : whole(v), native: v.eight, eight: true, tone }; });
    let left = room - items.reduce((n, it) => n + (it.p.len + 4 + 3 & ~3), 0); if (left < 0) return null;
    for (const it of [...items].sort((a, b) => b.tone - a.tone || a.p.len - b.p.len)) if (!it.native && it.p.len + 4 <= left) { it.eight = false; left -= it.p.len + 4; }
    return { low: items.filter(it => it.eight).length, make: () => {
      const ents = [], data = []; let at = 0;
      for (const { w, p, eight, tone } of items) {
        const x = p.make(), n = p.len, top = eight ? 127 : 32767, o = new Uint8Array(eight ? n + 7 & ~3 : 2 * n + 11 & ~3);
        for (let i = 0; i < n + 4; i++) { const s = i < n ? x[i] : tone ? x[p.loop + i - n] : x[n - 1], v = Math.max(-top - 1, Math.min(top, near(s * top))); if (eight) o[i] = v; else put16(o, 2 * i, v); }
        ents.push(entry(w, +eight, n, p.loop, p.r, base + at)); data.push(o); at += o.length;
      }
      return [ents, join(data)];
    } };
  }
  const out = {}, sets = [], effects = [...new Set(Array.from({ length: NSFX }, (_, i) => get16(P, B + 0x300 + i * 6)))].sort((a, b) => a - b);
  [sets[0], out['SND.BIN']] = packWaves(RESIDENT, 0, 0x80000).make(); const base = out['SND.BIN'].length, room = RING_AT - base;
  let files; [sets[1], files] = packEffects(effects.filter(w => !RESIDENT.includes(w))); files.forEach((f, i) => { out[`FX${'ABC'[i]}.BIN`] = f; });
  for (let s = 0; s < NSONG; s++) {
    const list = song(s); let r, cap = 1; for (let i = 0; !(r = packWaves(list, base, room, cap)); i++) cap = 1 - (i + 1) * .02;
    for (const spare of [4, 2.5, 1.6, 1.3]) { const t = packWaves(list, base, room, cap, spare); if (t && t.low <= r.low) { r = t; break; } }     // room left: keep more of the quiet high notes
    [sets[2 + s], out[`MUS${s}.BIN`]] = r.make();
  }
  const dir = new Uint8Array(sets.length * 256); sets.forEach((e, i) => { put32(dir, i * 256, e.length); dir.set(join(e), i * 256 + 4); }); out['SNDDIR.BIN'] = dir; return out;
}
const STEP = [7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143,
  157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552,
  1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487,
  12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767], NEXT = [-1, -1, -1, -1, 2, 4, 6, 8];
/* first value, packed samples */
function adpcm(x) {
  const v = Array.from(x, s => Math.max(-32768, Math.min(32767, near(s * 32767)))), o = new Uint8Array(Math.ceil(v.length / 8) * 4); let pred = v[0], idx = 0;
  v.forEach((t, i) => {
    const st = STEP[idx]; let d = t - pred, c = 0, q = st >> 3; if (d < 0) { c = 8; d = -d; }
    if (d >= st) { c |= 4; d -= st; q += st; } if (d >= st >> 1) { c |= 2; d -= st >> 1; q += st >> 1; } if (d >= st >> 2) { c |= 1; q += st >> 2; }
    pred = Math.max(-32768, Math.min(32767, c & 8 ? pred - q : pred + q)); idx = Math.max(0, Math.min(88, idx + NEXT[c & 7])); o[i >> 1] |= i & 1 ? c : c << 4;
  });
  return [v[0], o];
}
if (typeof module !== 'undefined') module.exports = { makeSounds };
