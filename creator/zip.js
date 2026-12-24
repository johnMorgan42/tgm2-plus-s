/* A zip of files = [[name, bytes]...], as a Blob. */
'use strict';
if (typeof module !== 'undefined') Object.assign(globalThis, require('./rom.js'));
async function zip(files) {
  const parts = [], list = []; let at = 0; const le = (o, p, n, v) => { for (let i = 0; i < n; i++) o[p + i] = v >>> 8 * i; };
  const add = b => { parts.push(b); at += b.length ?? b.size; };
  for (const [name, b] of files) {
    const packed = await new Response(new Blob([b]).stream().pipeThrough(new CompressionStream('deflate-raw'))).blob(), n = ascii(name), h = new Uint8Array(30 + n.length), c = new Uint8Array(46 + n.length);
    le(h, 0, 4, 0x04034B50); le(h, 4, 2, 20); le(h, 8, 2, 8); le(h, 12, 2, 0x5D98); le(h, 14, 4, crc32(b)); le(h, 18, 4, packed.size); le(h, 22, 4, b.length); le(h, 26, 2, n.length); h.set(n, 30);
    le(c, 0, 4, 0x02014B50); le(c, 4, 2, 20); c.set(h.subarray(4, 30), 6); le(c, 42, 4, at); c.set(n, 46); list.push(c); add(h); add(packed);
  }
  const from = at, end = new Uint8Array(22); list.forEach(add);
  le(end, 0, 4, 0x06054B50); le(end, 8, 2, files.length); le(end, 10, 2, files.length); le(end, 12, 4, at - from); le(end, 16, 4, from); add(end);
  return new Blob(parts, { type: 'application/zip' });
}
if (typeof module !== 'undefined') module.exports = { zip };
