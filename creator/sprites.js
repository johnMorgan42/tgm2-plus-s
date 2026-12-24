/* Converts the game's sprites into the Saturn's sprite files.

   Every shape the game can draw is in a table of 12-byte records in the program ROM. Each one becomes a plain VDP1
   picture: cropped, packed, and in one piece instead of 16x16 tiles.

   SPR.BIN and ITEM.BIN (big-endian)
     u32 'SPR1', u32 sprites, u32 pieces, u32 offset of packed data
     sprites x 8 bytes, sorted by tile: u32 tile, u16 first piece, u8 pieces, u8 kind
        kind 0: 16 colours; 1: 256 colours; 2: see-through black strip; 3: full-screen picture (first = picture << 8 | frame,
        pieces = 0), drawn by the background code; 4: like 0, but one solid colour (the packed data is that colour)
     pieces x 12 bytes: u8 x, y, width / 8, height; u32 data offset; u16 unpacked size / 8; u16 0 (used at run time)
     packed data: 0LLLLLLL then L+1 literal bytes, or 1MMMMMMM D: copy M+3 bytes from D+1 bytes back */
'use strict';
if (typeof module !== 'undefined') Object.assign(globalThis, require('./rom.js'));
/* pictures the arcade draws as full-screen sprites but the Saturn as a background: number, first tile, frames, palette */
const PICTURES = [[11, 0xE652, 16, 0x67D90], [12, 0xF912, 1, 0x681D0], [13, 0xFAF3, 1, 0x68590]];
const TABLE = [0xA5D08, 0xAAF60];
/* animations of the item battle are too big for work RAM, so they are in a file for the cartridge, except one that normal mode uses too */
const isItem = t => t >= 0x19D00 && t < 0x1C900 && !(t >= 0x1AD7C && t < 0x1AE50);
const STRIPS = [0xFACA, 0xFAD6];                                 // black with a different see-through level per column
const LEVELS = [32, 29, 25, 21, 17, 13, 9, 6];                   // share of background (of 32) for strip colours 0-7; src/sprites.c sets the same
const PATTERN = [[1, 9, 3, 11], [13, 5, 15, 7], [4, 12, 2, 10], [16, 8, 14, 6]];

function shapes(prog) {
  const s = new Map();
  for (let a = TABLE[0]; a + 12 <= TABLE[1]; a += 12) { const size = get32(prog, a + 4), x = get32(prog, a + 8); s.set(x & 0x7FFFF, [x & 0x7FFFF, (size >> 8 & 15) + 1, (size >> 24 & 15) + 1, x >> 23 & 1]); }
  return [...s.values()].sort((a, b) => a[0] - b[0]);
}
function picture(gfx, [t, w, h, deep]) {
  const W = w * 16, H = h * 16, d = new Uint8Array(W * H);
  for (let y = 0; y < H; y++) for (let x = 0; x < W; x++) {
    const n = (t + (y >> 4) * w + (x >> 4)) * 256 + (y & 15) * 16 + (x & 15);
    if (deep) d[y * W + x] = gfx[n];
    else { const b = gfx[t * 128 + (n - t * 256 >> 1)]; d[y * W + x] = x & 1 ? b & 15 : b >> 4; }
  }
  return { w: W, h: H, d };
}
/* is anything drawn in this rectangle? */
function used(a, x0, y0, x1, y1) { for (let y = y0; y < y1; y++) for (let x = x0; x < x1; x++) if (a.d[y * a.w + x]) return true; return false; }
/* the used part of a rectangle, widened to a multiple of 8 dots */
function cut(a, x0, y0, x1, y1) {
  if (!used(a, x0, y0, x1, y1)) return null;
  while (!used(a, x0, y0, x1, y0 + 1)) y0++; while (!used(a, x0, y1 - 1, x1, y1)) y1--;
  while (!used(a, x0, y0, x0 + 1, y1)) x0++; while (!used(a, x1 - 1, y0, x1, y1)) x1--;
  const real = x1 - x0, w = real + 7 & ~7, h = y1 - y0, d = new Uint8Array(w * h);
  for (let y = 0; y < h; y++) d.set(a.d.subarray((y0 + y) * a.w + x0, (y0 + y) * a.w + x1), y * w);
  return { x: x0, y: y0, w, h, d, real };
}
/* a frame with an empty middle becomes four bars */
function split(a) {
  const W = a.w, H = a.h, cy = H >> 1, cx = W >> 1; let l = cx, r = cx, t = cy, b = cy;
  while (l > 0 && !a.d[cy * W + l - 1]) l--; while (r < W && !a.d[cy * W + r]) r++;
  while (t > 0 && !a.d[(t - 1) * W + cx]) t--; while (b < H && !a.d[b * W + cx]) b++;
  while (used(a, l, t, r, b)) {                                  // corners can reach further in
    t += used(a, l, t, r, t + 1); b -= used(a, l, b - 1, r, b);
    l += used(a, l, t, l + 1, b); r -= used(a, r - 1, t, r, b);
  }
  if ((b - t) * (r - l) * 2 < H * W) return [cut(a, 0, 0, W, H)];
  return [cut(a, 0, 0, W, t), cut(a, 0, t, l, b), cut(a, r, t, W, b), cut(a, 0, b, W, H)];
}
/* per-column transparency as seven levels, mixed in a fine pattern */
function strip(a) {
  const o = new Uint8Array(a.d.length);
  for (let i = 0; i < o.length; i++) {
    const v = a.d[i], six = Math.min(63, 255 - v), alpha = v >= 0xC0 ? six << 2 | six >> 4 : 0; if (!v || !alpha) continue;
    const share = (256 - alpha) / 8; let k = 7; while (LEVELS[k] < share) k--;     // LEVELS[k] >= share > LEVELS[k + 1]
    const y = i / a.w | 0, x = i % a.w; o[i] = k === 7 ? 7 : k + ((LEVELS[k] - share) / (LEVELS[k] - LEVELS[k + 1]) > PATTERN[y & 3][x & 3] / 17);
  }
  return { ...a, d: o };
}
/* Lengths to try for a copy of up to m bytes. The last of equally good ones wins, so the order matters to the bytes that
   come out (not to the picture). This odd one gives the same file as the tested disc. */
function tries(m) {
  const slot = q => q === 3 && m > 4 && (m % 8 === 3 || m % 8 === 4) ? 0 : q % 8;
  return [...new Set([m, Math.max(3, m - 1), 3])].sort((a, b) => slot(a) - slot(b));
}
function pack(d) {
  const n = d.length, best = new Int32Array(n + 1), dist = new Uint16Array(n + 1);
  for (let o = 1; o <= Math.min(256, n - 1); o++)
    for (let i = n - 1, same = 0; i >= o; i--) { same = d[i] === d[i - o] ? same + 1 : 0; if (same > best[i]) { best[i] = same; dist[i] = o; } }
  const cost = new Int32Array(n + 1), pick = new Uint8Array(n + 1), run = new Uint8Array(n + 1);
  for (let i = n - 1; i >= 0; i--) {
    let c, k = 0, r = run[i + 1]; if (r > 0 && r < 128) { c = cost[i + 1] + 1; r++; } else { c = cost[i + 1] + 2; r = 1; }
    const m = Math.min(130, best[i]); if (m >= 3) for (const q of tries(m)) if (cost[i + q] + 2 <= c) { c = cost[i + q] + 2; k = q; r = 0; }
    cost[i] = c; pick[i] = k; run[i] = r;
  }
  const o = []; for (let i = 0; i < n;) if (run[i]) { const l = run[i]; o.push(l - 1); for (let j = 0; j < l; j++) o.push(d[i + j]); i += l; } else { o.push(0x80 | pick[i] - 3, dist[i] - 1); i += pick[i]; }
  return Uint8Array.from(o);
}
function unpack(z, n) {
  const o = new Uint8Array(n); let i = 0, p = 0;
  while (p < n) { const c = z[i++]; if (c < 128) { for (let k = 0; k <= c; k++) o[p++] = z[i++]; } else { const back = z[i++] + 1; for (let k = 0; k < (c & 127) + 3; k++, p++) o[p] = o[p - back]; } }
  return o;
}
function convertShape(gfx, s) {
  const a = picture(gfx, s); let kind, parts;
  if (STRIPS.includes(s[0])) { kind = 2; parts = [cut(strip(a), 0, 0, a.w, a.h)]; }
  else if (s[3]) { kind = 1; parts = split(a); }
  else {
    kind = 0; parts = [cut(a, 0, 0, a.w, a.h)]; const b = parts[0];
    if (b && b.real >= 8) {                                      // one colour: keep the true width in the size field
      let solid = true; for (let y = 0; y < b.h; y++) for (let x = 0; x < b.real; x++) solid &&= b.d[y * b.w + x] === b.d[0];
      if (solid) return [4, [[b.x, b.y, b.real, b.h, b.d.slice(0, 1), 8]]];
    }
  }
  return [kind, parts.filter(p => p).map(p => {
    let raw = p.d; if (kind !== 1) { raw = new Uint8Array(p.d.length / 2); for (let i = 0; i < raw.length; i++) raw[i] = p.d[2 * i] << 4 | p.d[2 * i + 1]; }
    if (raw.length & 7) raw = join([raw, new Uint8Array(-raw.length & 7)]);         // sizes are kept in units of 8 bytes
    return [p.x, p.y, p.w / 8, p.h, pack(raw), raw.length];
  })];
}
function spriteFile(gfx, todo, full) {
  const rows = [...full].map(([t, v]) => [t, v, 0, 3]), pieces = [], data = [], seen = new Map(); let size = 0;
  for (const s of todo) {
    const [kind, parts] = convertShape(gfx, s); rows.push([s[0], pieces.length, parts.length, kind]);
    for (const [x, y, w, h, z, n] of parts) {
      const key = String.fromCharCode(...z.subarray(0, 60000)) + z.subarray(60000).join(); if (!seen.has(key)) { seen.set(key, size); data.push(z); size += z.length; }
      pieces.push([x, y, w, h, seen.get(key), n / 8]);
    }
  }
  rows.sort((a, b) => a[0] - b[0]);
  const head = 16 + 8 * rows.length + 12 * pieces.length, o = new Uint8Array(head + size + 3 & ~3); let p = 16;
  o.set(ascii('SPR1')); put32(o, 4, rows.length); put32(o, 8, pieces.length); put32(o, 12, head);
  for (const [t, first, n, kind] of rows) { put32(o, p, t); put16(o, p + 4, first); o[p + 6] = n; o[p + 7] = kind; p += 8; }
  for (const [x, y, w, h, at, n] of pieces) { o[p] = x; o[p + 1] = y; o[p + 2] = w; o[p + 3] = h; put32(o, p + 4, at); put16(o, p + 8, n); p += 12; }
  for (const z of data) { o.set(z, p); p += z.length; }
  return o;
}
/* returns { 'SPR.BIN', 'ITEM.BIN' } */
function makeSprites({ prog, gfx }) {
  const full = new Map(), all = shapes(prog);
  for (const [n, t, count] of PICTURES) for (let k = 0; k < count; k++) { full.set(t + k * 300, n << 8 | k); full.set(t + k * 300 + 240, 0xFFFF); }
  return { 'SPR.BIN': spriteFile(gfx, all.filter(s => !full.has(s[0]) && !isItem(s[0])), full), 'ITEM.BIN': spriteFile(gfx, all.filter(s => isItem(s[0])), new Map()) };
}
if (typeof module !== 'undefined') module.exports = { PICTURES, makeSprites, unpack };
