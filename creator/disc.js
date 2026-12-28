/* Writes the Saturn disc: start-up area, file system, and raw sectors with their error-correction codes. */
'use strict';
if (typeof module !== 'undefined') Object.assign(globalThis, require('./rom.js'));
const RAW = 2352, LOAD = 0x06004000, TITLE = 'TETRIS THE ABSOLUTE THE GRANDMASTER 2+ S';

/* Sega's start-up code: 3,328 bytes that every Saturn disc carries and the console insists on.
   It is Sega's copyright, so it is not in this project: it is copied from a disc the user has. */
const BOOT_HASH = '96b8ea48819cfa589f24c40aa149c224c420dccf38b730f00156efe25c9bbc8f', BOOT_SIZE = 3328;
async function findBootCode(files) {
  for (const file of files) {
    const b = await file.read(0, 1 << 20), good = async d => d.length === BOOT_SIZE && d[0] === 0x4F && d[1] === 0x22 && sha256(d) === BOOT_HASH;
    /* a raw image has other bytes between the 2048-byte pieces: take those out first */
    if (b[0] === 0 && b[1] === 255 && b[11] === 0) { const at = b[15] === 2 ? 24 : 16, d = join(Array.from({ length: 2 }, (_, i) => b.subarray(i * RAW + at, i * RAW + at + 2048))).slice(256, 256 + BOOT_SIZE); if (await good(d)) return d; }
    for (let i = 0; i + BOOT_SIZE <= b.length; i += 2) if (b[i] === 0x4F && b[i + 1] === 0x22 && await good(b.subarray(i, i + BOOT_SIZE))) return b.slice(i, i + BOOT_SIZE);
  }
  throw new Problem('No Saturn start-up code was found in the disc image. Please choose track 1 of a Saturn game, as a .bin or .iso file.');
}
/* in plain code because browsers offer their own only to pages from the internet, not to a saved copy */
function sha256(m) {
  const primes = []; for (let n = 2; primes.length < 64; n++) if (primes.every(p => n % p)) primes.push(n);
  /* first 32 bits of the fraction of a root, by halving */
  const root = (p, e) => { let lo = 0n, hi = 1n << 40n; const want = BigInt(p) << BigInt(32 * e); while (hi - lo > 1n) { const mid = lo + hi >> 1n; if (mid ** BigInt(e) <= want) lo = mid; else hi = mid; } return Number(lo & 0xFFFFFFFFn) | 0; };
  const K = primes.map(p => root(p, 3)), H = primes.slice(0, 8).map(p => root(p, 2)), n = m.length, d = new Uint8Array(n + 72 & ~63), W = new Int32Array(64), rot = (x, k) => x >>> k | x << 32 - k;
  d.set(m); d[n] = 128; put32(d, d.length - 4, n * 8);
  for (let p = 0; p < d.length; p += 64) {
    for (let i = 0; i < 64; i++) W[i] = i < 16 ? get32(d, p + 4 * i) : W[i - 16] + W[i - 7] + (rot(W[i - 15], 7) ^ rot(W[i - 15], 18) ^ W[i - 15] >>> 3) + (rot(W[i - 2], 17) ^ rot(W[i - 2], 19) ^ W[i - 2] >>> 10);
    let [a, b, c, e4, e, f, g, h] = H;
    for (let i = 0; i < 64; i++) { const t = h + (rot(e, 6) ^ rot(e, 11) ^ rot(e, 25)) + (e & f ^ ~e & g) + K[i] + W[i] | 0, u = (rot(a, 2) ^ rot(a, 13) ^ rot(a, 22)) + (a & b ^ a & c ^ b & c) | 0; h = g; g = f; f = e; e = e4 + t | 0; e4 = c; c = b; b = a; a = t + u | 0; }
    [a, b, c, e4, e, f, g, h].forEach((v, i) => { H[i] = H[i] + v | 0; });
  }
  return H.map(v => (v >>> 0).toString(16).padStart(8, '0')).join('');
}

/* The first 16 sectors: description, Sega's code, the regions the disc runs in, and the jump to the program */
function startArea(boot, size) {
  const o = new Uint8Array(0x8000), put = (at, s) => o.set(ascii(s), at);
  put(0, 'SEGA SEGASATURN SEGA TP HOMEBREWTGM2PLUSS V1.00020261224CD-1/1  JTUE      '); o.fill(32, 74, 208); put(80, 'J'); put(96, TITLE);
  put32(o, 0xE0, 0x1800); put32(o, 0xF0, LOAD); put32(o, 0xF4, size); o.set(boot, 0x100);
  ['For JAPAN.', 'For TAIWAN and PHILIPINES.', 'For USA and CANADA.', 'For EUROPE.'].forEach((s, i) => { put32(o, 0xE00 + 32 * i, 0xA00E0009); put(0xE04 + 32 * i, s.padEnd(28)); });     // each a jump over itself
  [0x9108, 0xE010, 0x2100, 0xE001, 0x2100, 0xD103, 0x412B, 0x0009, 0, 0, 0xFE92].forEach((v, i) => put16(o, 0xE80 + 2 * i, v)); put32(o, 0xE98, LOAD);     // empty the processor's cache, go to LOAD
  return o;
}
/* SUMS.BIN, with which the game checks what it reads: name and sum of the longwords of all sectors, for each file (63 at most, sorted by name).
   The last longword is the sum of those before it. */
function sumsFile(files) {
  const o = new Uint8Array(1024), sum = b => { let s = 0; for (let i = 0; i < b.length; i += 4) s = s + (b[i] << 24 | b[i + 1] << 16 | b[i + 2] << 8 | b[i + 3]) | 0; return s; };     // a missing byte counts as 0
  if (files.length > 63) throw new Error('too many files');
  [...files].sort(([a], [b]) => a < b ? -1 : 1).forEach(([name, b], i) => { o.set(ascii(name), 16 * i); put32(o, 16 * i + 12, sum(b)); }); put32(o, 1020, sum(o)); return o;
}
/* files = [[name, bytes]...]; the console runs the first one, so its name must sort first */
function makeImage(boot, files) {
  const up = n => Math.ceil(n / 2048), both = (o, at, v) => { for (let i = 0; i < 4; i++) { o[at + i] = v >>> 8 * i; o[at + 7 - i] = v >>> 8 * i; } }, both2 = (o, at, v) => { o[at] = o[at + 3] = v; o[at + 1] = o[at + 2] = v >> 8; };
  const record = (name, lba, size, folder) => { const n = 33 + name.length, o = new Uint8Array(n + (n & 1)); o[0] = o.length; both(o, 2, lba); both(o, 10, size); o.set([126, 12, 24], 18); o[25] = folder ? 2 : 0; both2(o, 28, 1); o[32] = name.length; o.set(ascii(name), 33); return o; };
  let lba = 21; const recs = [record('\0', 20, 2048, true), record('\x01', 20, 2048, true)], at = files.map(([name, b]) => { recs.push(record(name + ';1', lba, b.length)); lba += up(b.length); return lba - up(b.length); });
  const o = new Uint8Array((lba + 150) * 2048), S = 16 * 2048;   // 150 sectors of run-out, so the drive can read ahead
  o.set(startArea(boot, files[0][1].length)); o.fill(32, S + 8, S + 72); o.set(ascii('\x01CD001\x01'), S); o.set(ascii('SEGA SEGASATURN'), S + 8); o.set(ascii('TGM2_PLUS_S'), S + 40);
  both(o, S + 80, lba + 150); both2(o, S + 120, 1); both2(o, S + 124, 1); both2(o, S + 128, 2048); both(o, S + 132, 10); o[S + 140] = 18; o[S + 151] = 19; o.set(record('\0', 20, 2048, true), S + 156);
  o.fill(32, S + 190, S + 813); o.set(ascii('2026122400000000\0'.repeat(2) + '0000000000000000\0'.repeat(2) + '\x01'), S + 813);
  o.set(ascii('\xffCD001\x01'), S + 2048); o.set([1, 0, 20, 0, 0, 0, 1, 0], S + 2 * 2048); o.set([1, 0, 0, 0, 0, 20, 0, 1], S + 3 * 2048); o.set(join(recs), S + 4 * 2048);
  files.forEach(([, b], i) => o.set(b, at[i] * 2048)); return o;
}
const F2 = new Uint8Array(256), B2 = new Uint8Array(256), EDC = new Uint32Array(256);
for (let i = 0; i < 256; i++) { const j = i << 1 ^ (i & 128 ? 0x11D : 0); let e = i; F2[i] = j; B2[(i ^ j) & 255] = i; for (let k = 0; k < 8; k++) e = e >>> 1 ^ (e & 1 ? 0xD8018001 : 0); EDC[i] = e >>> 0; }
/* 2048-byte sectors to raw ones */
function rawSectors(d) {
  const n = d.length / 2048, o = new Uint8Array(n * RAW), bcd = v => (v / 10 | 0) << 4 | v % 10;
  const ecc = (s, major, minor, mul, inc, to) => { const all = major * minor; for (let m = 0; m < major; m++) { let ix = (m >> 1) * mul + (m & 1), a = 0, b = 0; for (let i = 0; i < minor; i++) { const t = o[s + 12 + ix]; ix += inc; if (ix >= all) ix -= all; a ^= t; b ^= t; a = F2[a]; } a = B2[F2[a] ^ b]; o[s + to + m] = a; o[s + to + major + m] = a ^ b; } };
  for (let i = 0; i < n; i++) {
    const s = i * RAW, t = i + 150; let e = 0;
    o.fill(255, s + 1, s + 11); o[s + 12] = bcd(t / 4500 | 0); o[s + 13] = bcd((t / 75 | 0) % 60); o[s + 14] = bcd(t % 75); o[s + 15] = 1; o.set(d.subarray(i * 2048, i * 2048 + 2048), s + 16);
    for (let k = s; k < s + 2064; k++) e = e >>> 8 ^ EDC[(e ^ o[k]) & 255];
    for (let k = 0; k < 4; k++) o[s + 2064 + k] = e >>> 8 * k;
    ecc(s, 86, 24, 2, 86, 2076); ecc(s, 52, 43, 86, 88, 2248);
  }
  return o;
}
if (typeof module !== 'undefined') module.exports = { RAW, findBootCode, sumsFile, makeImage, rawSectors };
