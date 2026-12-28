/* From the user's files to the finished disc image. */
'use strict';
if (typeof module !== 'undefined') Object.assign(globalThis, require('./rom.js'), require('./program.js'), require('./sprites.js'), require('./pictures.js'), require('./sound.js'), require('./disc.js'));
/* A file for the arcade game or for the Saturn disc is { name, size, read(from, length) }. Returns { image, crc, files }.
   extra: more files for the disc, for tests */
async function createDisc(romFiles, discFiles, kit, progress = () => {}, extra = {}) {
  progress(0, 'Checking your files'); const boot = await findBootCode(discFiles), roms = await readRoms(romFiles);
  progress(.05, 'Building the program'); const { 'MAIN.BIN': main, ...made } = makeProgram(roms, kit); made['NV.BIN'] = roms.settings;
  progress(.07, 'Converting the music and sound effects'); Object.assign(made, makeSounds(roms));
  progress(.2, 'Converting the sprites'); Object.assign(made, makeSprites(roms));
  for (let i = 0; i < 14; i++) { progress(.25 + .7 * i / 14, `Converting picture ${i + 1} of 14`); Object.assign(made, makePicture(roms, i)); }
  progress(.95, 'Writing the disc'); Object.assign(made, extra); const first = new Uint8Array(Math.max(0x20000, Math.ceil(main.length / 2048) * 2048)); first.set(main);
  made['SUMS.BIN'] = sumsFile([['0TGM2.BIN', first], ...Object.entries(made)]);
  const files = [['0TGM2.BIN', first], ...Object.entries(made).sort(([a], [b]) => a < b ? -1 : 1)], image = rawSectors(makeImage(boot, files));
  return { image, crc: crc32(image), files };
}
if (typeof module !== 'undefined') module.exports = { createDisc };
