/* Finds the arcade game's chips in the files the user gave, by checksum, so names and folders do not matter. */
'use strict';
class Problem extends Error {}
const CRC = new Uint32Array(256);
for (let i = 0; i < 256; i++) { let c = i; for (let k = 0; k < 8; k++) c = c >>> 1 ^ (c & 1 ? 0xEDB88320 : 0); CRC[i] = c; }
function crc32(b, c = 0) { c = ~c; for (let i = 0; i < b.length; i++) c = c >>> 8 ^ CRC[(c ^ b[i]) & 255]; return ~c >>> 0; }

/* graphics chips come in pairs, each pair giving 4 MB from this address on */
const GFX_AT = 0xC00000, GFX_END = 0x2C00000;
const GFX = [0xd77cff9c, 0xf012b583, 0x078cafc3, 0x1f91446b, 0x40fbd259, 0x186c935f, 0xc17dc48a, 0xe4dba5da,
             0xdab1b2c5, 0xaae696b3, 0xe953ace1, 0x9da3b976, 0x233087fe, 0x9da831c7, 0x303a5240, 0x2240ebf6];
const PROG_LOW = 0x7599fb19, PROG_HIGH = 0x38bc626c, SOUND = 0x9155eca6, SETTINGS = 0xb2328b40;

async function inflate(b) {
  const s = new Blob([b]).stream().pipeThrough(new DecompressionStream('deflate-raw'));
  return new Uint8Array(await new Response(s).arrayBuffer());
}

/* file = { name, size, read(from, length) }; returns [{ crc, get }] */
async function entries(file) {
  const head = await file.read(0, 4);
  if (head[0] === 0x37 && head[1] === 0x7A) throw new Problem(`${file.name} is a .7z file. Please unpack it, pack it again as a .zip, and choose that.`);
  if (head[0] !== 0x50 || head[1] !== 0x4B) {                   // not a zip: perhaps one chip on its own
    if (file.size > 1 << 23) return [];
    const b = await file.read(0, file.size); return [{ crc: crc32(b), get: async () => b }];
  }
  const tail = await file.read(Math.max(0, file.size - 65557), 65557), v = new DataView(tail.buffer, tail.byteOffset, tail.length);
  let e = tail.length - 22; while (e >= 0 && v.getUint32(e, true) !== 0x06054B50) e--;
  if (e < 0) throw new Problem(`${file.name} is damaged or incomplete.`);
  const n = v.getUint16(e + 10, true), dir = await file.read(v.getUint32(e + 16, true), v.getUint32(e + 12, true));
  const d = new DataView(dir.buffer, dir.byteOffset, dir.length), out = [];
  for (let i = 0, p = 0; i < n && p + 46 <= dir.length && d.getUint32(p, true) === 0x02014B50; i++) {
    const how = d.getUint16(p + 10, true), crc = d.getUint32(p + 16, true), packed = d.getUint32(p + 20, true), at = d.getUint32(p + 42, true);
    out.push({ crc, get: async () => {
      const h = await file.read(at, 30), b = await file.read(at + 30 + (h[26] | h[27] << 8) + (h[28] | h[29] << 8), packed);
      let r; try { r = how === 8 ? await inflate(b) : how === 0 ? b : null; } catch { r = null; }
      if (!r || crc32(r) !== crc) throw new Problem(`${file.name} is damaged, or packed in a way this page cannot read.`);
      return r;
    } });
    p += 46 + d.getUint16(p + 28, true) + d.getUint16(p + 30, true) + d.getUint16(p + 32, true);
  }
  return out;
}

async function readRoms(files) {
  const have = new Map(); for (const f of files) for (const e of await entries(f)) have.set(e.crc, e);
  const lack = c => !have.has(c), get = c => have.get(c).get();
  if (lack(PROG_LOW) || lack(PROG_HIGH)) throw new Problem('This is not the right game. It must be "Tetris: The Absolute - The Grand Master 2 Plus", the set called tgm2p.');
  if (GFX.some(lack) || lack(SOUND)) throw new Problem('That file has the program but not all of the pictures and sound. Some collections keep those in tgm2.zip: choose tgm2p.zip and tgm2.zip together.');
  if (lack(SETTINGS)) throw new Problem('tgm2p.default.nv is missing from that file, so it comes from an older collection. A newer tgm2p.zip has it.');
  /* the chips hold 16-bit words, low byte first; two chips side by side make 32 bits */
  const h = await get(PROG_HIGH), l = await get(PROG_LOW), prog = new Uint8Array(0x100000);
  for (let i = 0, o = 0; i < h.length; i += 2, o += 4) { prog[o] = h[i + 1]; prog[o + 1] = h[i]; prog[o + 2] = l[i + 1]; prog[o + 3] = l[i]; }
  const gfx = new Uint8Array(GFX_END), g = new Uint16Array(gfx.buffer);
  for (let k = 0; k < 16; k++) {
    const b = await get(GFX[k]), c = new Uint16Array(b.buffer, b.byteOffset, b.length / 2);
    for (let i = 0, o = (GFX_AT + (k >> 1) * 0x400000) / 2 + (k & 1); i < c.length; i++, o += 2) g[o] = c[i];
  }
  return { prog, gfx, sound: await get(SOUND), settings: await get(SETTINGS) };
}

/* big-endian helpers */
const get16 = (b, a) => b[a] << 8 | b[a + 1], get32 = (b, a) => (b[a] << 24 | b[a + 1] << 16 | b[a + 2] << 8 | b[a + 3]) >>> 0;
const put16 = (b, a, v) => { b[a] = v >> 8; b[a + 1] = v; }, put32 = (b, a, v) => { b[a] = v >>> 24; b[a + 1] = v >>> 16; b[a + 2] = v >>> 8; b[a + 3] = v; };
const ascii = s => Uint8Array.from(s, c => c.charCodeAt(0));
function join(parts) { const o = new Uint8Array(parts.reduce((n, p) => n + p.length, 0)); let at = 0; for (const p of parts) { o.set(p, at); at += p.length; } return o; }
if (typeof module !== 'undefined') module.exports = { Problem, crc32, readRoms, get16, get32, put16, put32, ascii, join };
