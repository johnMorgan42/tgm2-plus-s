/* node make.js cue OUT.cue KIT ROMZIP SATURNDISC [more files]   write a disc
   node make.js page KIT ROMZIP SATURNDISC                       write ../index.html, with the checksum of a correct disc in it */
'use strict';
const fs = require('fs'), path = require('path'), { createDisc } = require('./create.js');
const open = p => { const h = fs.openSync(p); return { name: path.basename(p), size: fs.fstatSync(h).size, read: async (at, n) => { const b = Buffer.alloc(n); return new Uint8Array(b.buffer, b.byteOffset, fs.readSync(h, b, 0, n, at)); } }; };
(async () => {
  const [what, ...rest] = process.argv.slice(2), out = what === 'cue' ? rest.shift() : null, [kitFile, rom, disc, ...more] = rest, kit = JSON.parse(fs.readFileSync(kitFile));
  const { image, crc } = await createDisc([open(rom)], [open(disc)], kit, undefined, Object.fromEntries(more.map(p => [path.basename(p), new Uint8Array(fs.readFileSync(p))])));
  if (out) {
    const bin = out.replace(/\.cue$/, '') + '.bin'; fs.writeFileSync(bin, image);
    fs.writeFileSync(out, `FILE "${path.basename(bin)}" BINARY\r\n  TRACK 01 MODE1/2352\r\n    INDEX 01 00:00:00\r\n`); return console.log(bin, image.length, 'bytes, checksum', crc);
  }
  kit.crc = crc; const code = ['rom', 'program', 'sprites', 'pictures', 'sound', 'disc', 'zip', 'create'].map(f => fs.readFileSync(path.join(__dirname, f + '.js'), 'utf8').split('\n').filter(l => !l.startsWith('if (typeof module') && l !== "'use strict';").join('\n')).join('\n');
  const map = { '@CODE@': "'use strict';\n" + code, '@KIT@': JSON.stringify(kit) }, page = fs.readFileSync(path.join(__dirname, 'page.html'), 'utf8').replace(/@(CODE|KIT)@/g, m => map[m]);
  if (code.includes('</script')) throw new Error('the code would end the page early');
  fs.writeFileSync(path.join(__dirname, '../index.html'), page); console.log('index.html', page.length, 'bytes, checksum', crc);
})();
