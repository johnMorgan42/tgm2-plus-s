/* Converts the backgrounds and full-screen pictures into Saturn VDP2 data.

   0-10 are the backgrounds. 11 is the title (16 frames), 12 the copyright screen and 13 the Arika logo: the arcade
   draws those three as full-screen sprites, but here they are shown the same way as a background.

   BGnn_16.BIN and BGnn_32.BIN (11-13: only _16), all values big-endian
     0x0000  'TGBG', u32 frames, u32 persistent cells, u32 total cells,
             u32 offset of cell data, u32 file size, u32 checksum, u32 largest upload
     0x0020  frames x (u32 first transient cell, u32 transient cell count)
     0x0200  64 palettes x 16 colours, Saturn BGR555
     0x0A00  frames x 1200 u16: bits 0-13 cell, 14 horizontal flip, 15 vertical flip
             cell < persistent: always in VRAM; otherwise transient number + persistent
     then    one palette number (u8) per cell
     then    cells, 32 bytes each: persistent first, then each frame's transients in a run
   The checksum is the sum of all longwords from 0x20 to the end.

   Only + - * / are used on fractions, because every browser gives exactly the same result for those. */
'use strict';
if (typeof module !== 'undefined') Object.assign(globalThis, require('./rom.js'), require('./sprites.js'));
const NPAL = 64, NCOL = 16, CELLS = 1200;                        // 40 x 30 cells on screen
const VRAM_CELLS = 0x78000 / 32;                                 // VRAM the player gives to background cells
const ROOM = { 16: 0x300000 - 0x25E000, 32: 0x142000 };          // memory for one background: BG_AT to BG_END and BG_ROOM in src/hw.h

/* frames of 320 x 240 dots, and the address of their 256 colours */
function framesOf({ prog, gfx }, i) {
  const special = PICTURES.find(p => p[0] === i), out = [];
  if (special) {
    const [, t, n, pal] = special;                               // a 256 dots wide part, and a 64 dots wide one beside it
    for (let k = 0; k < n; k++) {
      const f = new Uint8Array(76800), left = t + k * 300, right = left + 240;
      for (let y = 0; y < 240; y++) for (let x = 0; x < 320; x++) { const tx = x >> 4, ty = y >> 4; f[y * 320 + x] = gfx[(tx < 16 ? left + ty * 16 + tx : right + ty * 4 + tx - 16) * 256 + (y & 15) * 16 + (x & 15)]; }
      out.push(f);
    }
    return { frames: out, pal };
  }
  const at = get32(prog, 0x68B58 + i * 4), head = get32(prog, at), wide = head & 0x100000, high = (head >>> 16 & 3) << 16;
  for (let k = 0; k < 32; k++) {                                 // one big map, 4 frames across and 8 down, stored in columns
    const f = new Uint8Array(76800), x0 = (k & 3) * 20, y0 = (k >> 2) * 15;
    for (let ty = 0; ty < 15; ty++) for (let tx = 0; tx < 20; tx++) {
      const n = (x0 + tx) * 120 + y0 + ty, tile = wide ? get32(prog, at + 8 + 4 * n) & 0x7FFFF : get16(prog, at + 8 + 2 * n) + high;
      for (let y = 0; y < 16; y++) f.set(gfx.subarray(tile * 256 + y * 16, tile * 256 + y * 16 + 16), (ty * 16 + y) * 320 + tx * 16);
    }
    out.push(f);
  }
  return { frames: out, pal: 0x60110 + i * 0x400 };
}

const text = b => String.fromCharCode.apply(null, b);
/* 64 palettes of 16 colours for cells = [{ n: different colours, c: colours, w: how many dots of each, use }], by clustering */
function makePalettes(cells, rgb) {
  let seed = 12345; const random = () => (seed = (Math.imul(seed, 1103515245) + 12345) >>> 0) / 4294967296;
  /* picks one of the numbers below n, more often where weight is high */
  const choose = (n, weight) => { let s = 0; for (let i = 0; i < n; i++) s += weight(i); let r = random() * s; for (let i = 0; i < n; i++) if ((r -= weight(i)) < 0) return i; return n - 1; };
  const D = new Float64Array(256 * NPAL), P = new Float64Array(NPAL * NCOL * 3);
  const near2 = (k, c) => { let b = 1e9, at = 0; for (let j = 0, p = k * NCOL * 3; j < NCOL; j++, p += 3) { const x = rgb[3 * c] - P[p], y = rgb[3 * c + 1] - P[p + 1], z = rgb[3 * c + 2] - P[p + 2], d = x * x + y * y + z * z; if (d < b) { b = d; at = j; } } return [b, at]; };
  const measure = k => { for (let c = 0; c < 256; c++) D[c * NPAL + k] = near2(k, c)[0]; };
  const err = new Float64Array(NPAL), errors = cell => { err.fill(0); for (let i = 0; i < cell.n; i++) { const w = cell.w[i]; for (let k = 0, d = cell.c[i] * NPAL; k < NPAL; k++) err[k] += w * D[d + k]; } };
  const assign = list => { for (const cell of list) { errors(cell); let b = 0; for (let k = 1; k < NPAL; k++) if (err[k] < err[b]) b = k; cell.k = b; cell.e = err[b]; } };
  /* better colours for palette k, for the dots counted in h */
  const improve = (k, h, rounds) => {
    for (let r = 0; r < rounds; r++) {
      const s = new Float64Array(NCOL * 4), bad = new Float64Array(256);
      for (let c = 0; c < 256; c++) if (h[c]) { const [d, j] = near2(k, c); s[4 * j] += h[c]; for (let q = 0; q < 3; q++) s[4 * j + 1 + q] += h[c] * rgb[3 * c + q]; bad[c] = h[c] * d; }
      for (let j = 0; j < NCOL; j++) {
        const p = (k * NCOL + j) * 3; if (s[4 * j]) { for (let q = 0; q < 3; q++) P[p + q] = s[4 * j + 1 + q] / s[4 * j]; continue; }
        let c = 0; for (let i = 1; i < 256; i++) if (bad[i] > bad[c]) c = i; if (bad[c]) for (let q = 0; q < 3; q++) P[p + q] = rgb[3 * c + q]; bad[c] = 0;      // unused: give it to the worst colour
      }
    }
  };
  const start = (k, h) => {                                      // first colours: far apart, but common ones first
    const d = new Float64Array(256).fill(1e9);
    for (let j = 0; j < NCOL; j++) {
      const c = choose(256, i => h[i] * d[i]); for (let q = 0; q < 3; q++) P[(k * NCOL + j) * 3 + q] = rgb[3 * c + q];
      for (let i = 0; i < 256; i++) { const x = rgb[3 * i] - rgb[3 * c], y = rgb[3 * i + 1] - rgb[3 * c + 1], z = rgb[3 * i + 2] - rgb[3 * c + 2]; d[i] = Math.min(d[i], x * x + y * y + z * z); }
    }
  };
  const count = list => { const h = new Float64Array(NPAL * 256); for (const c of list) for (let i = 0; i < c.n; i++) h[c.k * 256 + c.c[i]] += c.w[i] * c.use; return h; };
  /* start from cells with much the same colours on average */
  const few = cells.length > 6000 ? Array.from({ length: 6000 }, (_, i) => cells[Math.floor((i + random()) * cells.length / 6000)]) : cells;
  for (const c of few) { c.m = [0, 0, 0]; let v = 0; for (let i = 0; i < c.n; i++) for (let q = 0; q < 3; q++) { const x = rgb[3 * c.c[i] + q]; c.m[q] += c.w[i] * x / 64; v += c.w[i] * x * x / 64; } c.m.push(Math.sqrt(Math.max(0, v - c.m[0] * c.m[0] - c.m[1] * c.m[1] - c.m[2] * c.m[2]))); c.d = 1e9; }
  for (let k = 0; k < NPAL; k++) { const m = few[choose(few.length, i => few[i].d * few[i].use)].m; for (const c of few) { let d = 0; for (let q = 0; q < 4; q++) d += (c.m[q] - m[q]) * (c.m[q] - m[q]); if (d < c.d) { c.d = d; c.k = k; } } }
  let h = count(few); const all = count([]); for (let i = 0; i < h.length; i++) all[i % 256] += h[i];
  for (let k = 0; k < NPAL; k++) { let g = h.subarray(k * 256, k * 256 + 256); if (!g.some(x => x)) g = all.subarray(0, 256); start(k, g); improve(k, g, 8); measure(k); }
  for (let r = 0; r < 26; r++) {
    const list = r < 22 ? few : cells; assign(list); h = count(list);
    const worst = r < 18 ? [...list].sort((a, b) => b.e * b.use - a.e * a.use) : null; let next = 0;
    for (let k = 0; k < NPAL; k++) {
      const g = h.subarray(k * 256, k * 256 + 256);
      if (g.some(x => x)) improve(k, g, 3); else if (worst) { const c = worst[next++ % worst.length]; for (let i = 0; i < c.n; i++) g[c.c[i]] += c.w[i]; start(k, g); improve(k, g, 8); }
      measure(k);
    }
  }
  const P5 = P.map(v => Math.max(0, Math.min(31, Math.round(v / 255 * 31))));      // what the Saturn can show
  P.set(P5.map(v => v * 255 / 31)); const pick = new Uint8Array(256 * NPAL);
  for (let k = 0; k < NPAL; k++) { measure(k); for (let c = 0; c < 256; c++) pick[c * NPAL + k] = near2(k, c)[1]; }
  assign(cells); return { P5, pick };
}

/* returns { 'BGnn_16.BIN', 'BGnn_32.BIN' } */
function makePicture(roms, number) {
  const { frames, pal } = framesOf(roms, number), rgb = new Float64Array(768); for (let i = 0; i < 768; i++) rgb[i] = roms.prog[pal + (i / 3 | 0) * 4 + i % 3];
  /* the different cells */
  const seen = new Map(), cells = [], where = new Uint32Array(frames.length * CELLS), b = new Uint8Array(64);
  frames.forEach((f, n) => { for (let i = 0; i < CELLS; i++) {
    const at = (i / 40 | 0) * 2560 + i % 40 * 8; for (let y = 0; y < 8; y++) for (let x = 0; x < 8; x++) b[y * 8 + x] = f[at + y * 320 + x];
    const key = text(b); let id = seen.get(key);
    if (id === undefined) { seen.set(key, id = cells.length); const c = [], w = []; for (const v of b) { const q = c.indexOf(v); if (q < 0) { c.push(v); w.push(1); } else w[q]++; } cells.push({ n: c.length, c, w, use: 0, dots: b.slice() }); }
    cells[id].use++; where[n * CELLS + i] = id;
  } });
  const { P5, pick } = makePalettes(cells, rgb);
  /* merge cells that are now equal, also when mirrored */
  const final = new Map(), out = [];
  for (const c of cells) {
    const d = c.dots.map(v => pick[v * NPAL + c.k]), four = [0, 7, 56, 63].map(m => text(d.map((_, i) => d[i ^ m]))); let f = 0;
    for (let i = 1; i < 4; i++) if (four[i] < four[f]) f = i;
    const key = four[f] + String.fromCharCode(c.k); if (!final.has(key)) { final.set(key, out.length); out.push({ k: c.k, dots: d.map((_, i) => d[i ^ [0, 7, 56, 63][f]]) }); }
    c.id = final.get(key); c.flip = f;
  }
  const name = n => `BG${String(number).padStart(2, '0')}_${n}.BIN`, made = {};
  const every = step => frames.map((_, i) => i).filter(i => i % step === 0).map(n => Array.from({ length: CELLS }, (_, i) => cells[where[n * CELLS + i]]));
  made[name(16)] = pictureFile(every(frames.length === 32 ? 2 : 1), out, P5); if (frames.length === 32) made[name(32)] = pictureFile(every(1), out, P5);
  for (const n of [16, 32]) if (made[name(n)]?.length > ROOM[n]) throw new Error(name(n) + ' is too big');
  return made;
}
function pictureFile(maps, cells, P5) {
  const n = maps.length, use = maps.map(m => [...new Set(m.map(c => c.id))].sort((a, b) => a - b)), count = new Uint8Array(cells.length); for (const u of use) for (const i of u) count[i]++;
  let least = Math.min(2, n), kept, most;                        // cells in at least this many frames stay in VRAM
  for (;; least++) { kept = 0; for (const c of count) kept += c >= least; most = Math.max(...use.map(u => u.filter(i => count[i] < least).length)); if (kept + 2 * most <= VRAM_CELLS) break; }     // too many: repeat the least shared ones
  const num = new Int32Array(cells.length), order = []; count.forEach((c, i) => { if (c >= least) { num[i] = order.length; order.push(i); } });
  const table = [], words = new Uint8Array(n * CELLS * 2); let first = 0;
  maps.forEach((m, f) => { const own = use[f].filter(i => count[i] < least); own.forEach((i, k) => { num[i] = kept + k; order.push(i); }); table.push([first, own.length]); first += own.length; m.forEach((c, i) => put16(words, (f * CELLS + i) * 2, num[c.id] | c.flip << 14)); });
  const at = 0xA00 + words.length + order.length + 31 & ~31, o = new Uint8Array(at + order.length * 32);
  o.set(ascii('TGBG')); [n, kept, order.length, at, o.length, 0, most].forEach((v, i) => put32(o, 4 + 4 * i, v)); table.forEach(([a, c], i) => { put32(o, 0x20 + 8 * i, a); put32(o, 0x24 + 8 * i, c); });
  for (let i = 0; i < NPAL * NCOL; i++) put16(o, 0x200 + 2 * i, 0x8000 | P5[3 * i + 2] << 10 | P5[3 * i + 1] << 5 | P5[3 * i]);
  o.set(words, 0xA00); order.forEach((id, i) => { const { k, dots } = cells[id]; o[0xA00 + words.length + i] = k; for (let j = 0; j < 32; j++) o[at + i * 32 + j] = dots[2 * j] << 4 | dots[2 * j + 1]; });
  let sum = 0; for (let i = 0x20; i < o.length; i += 4) sum = sum + get32(o, i) >>> 0; put32(o, 0x18, sum); return o;
}
if (typeof module !== 'undefined') module.exports = { framesOf, makePicture };
