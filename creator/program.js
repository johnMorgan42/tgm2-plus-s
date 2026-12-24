/* Makes the Saturn program out of the arcade one, following kit.json (see tools/makekit.py): the game's parts are copied to
   their new places, addresses that point to them are corrected, and this project's own code is added. */
'use strict';
if (typeof module !== 'undefined') Object.assign(globalThis, require('./rom.js'));
function makeProgram({ prog }, kit) {
  const un = s => Uint8Array.from(atob(s), c => c.charCodeAt(0)), files = kit.sizes.map(n => new Uint8Array(n));
  for (const [f, to, from, n] of kit.copy) files[f].set(prog.subarray(from, from + n), to);
  for (const [distance, list] of kit.moved) {
    let at = 0, n = 0, shift = 0;
    for (const b of un(list)) {
      n |= (b & 127) << shift; shift += 7; if (b & 128) continue;
      at += 2 * n; n = shift = 0; const f = at < kit.sizes[0] ? 0 : 1, p = at - f * kit.sizes[0]; put32(files[f], p, get32(files[f], p) + distance);
    }
  }
  for (const [f, at, bytes] of kit.own) files[f].set(un(bytes), at);
  return { 'MAIN.BIN': files[0], 'GAME.BIN': files[1] };
}
if (typeof module !== 'undefined') module.exports = { makeProgram };
