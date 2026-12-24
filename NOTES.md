# How the port works

The arcade board and the Saturn have the same family of processor, the SH-2, so the game's own program runs on the Saturn. `tools/gen.py`
turns the program ROM into labelled assembler, which is built again with everything at new addresses, and new code in `src/` takes the
place of the arcade's video, sound, controls and settings memory.

`make ROMZIP=/path/tgm2p.zip` produces, in `build/`:

- `code_*.s`, `data_*.s`, `vars.s`, `boot.s`: the program as labelled SH-2 assembler (171 code files, about 750 routines)
- `arcade.rom`: rebuilt at the original addresses. The build stops unless it is byte-for-byte the original.
- `moved.rom`: an arcade test version with code, constants, data and variables all at new addresses
- `saturn.elf`: the Saturn program. `probe.elf`: the same addresses with arcade hardware, only for the tests

`make disc EXTRA=-DINFO=1` starts with the counters shown (run `touch src/*.c` when switching between the two).

The disc creator cannot run a compiler, and must not contain the game. So `tools/makekit.py` compares the finished Saturn program with the
arcade ROM and writes down only the differences (`kit.json`), and `creator/program.js` applies them to the user's ROM set.

## Files
- `creator/`: the disc creator. `rom.js` finds the arcade's chips, `program.js` makes the program, `pictures.js`, `sprites.js` and `sound.js` convert
  graphics and samples (formats are described at the top), `disc.js` writes the disc, `create.js` does all of it in order. `make.js` runs the same code
  from the command line and puts everything into one page. No fractions are left to the browser's own rounding, so every browser makes the same disc.
- `tools/analyse.py` finds code, literals and switch tables. `tools/layout.py` lists the ROM's parts and every pointer in its data.
  `tools/gen.py` writes the source. `tools/romstores.py` lists stores into read-only data.
- `symbols.txt` gives names to original addresses. Add names here as routines are understood.
- `ld/*.ld` one file per layout. `src/` hand-written Saturn code: `start.s`, `fixes.s`, `macros.inc`.
- `test/all.sh sim|mame|probe` runs the checks. `test/sh2run.c` is the processor simulator.

- `src/game.c` start-up, frame interrupt, pause, replaced game routines. `pads.c` controls. `save.c` backup memory. `sprites.c` sprite list to VDP1 commands.
  `background.c` pictures, run on the second processor. `sound.c` plays the arcade sound chip's writes on the SCSP. `cd.c`, `text.c`.
- `video/ref.c` draws arcade video memory on a PC, as the reference. `test/saturn/` runs discs in Mednafen
  (`emu.sh`, with a stand-in start-up ROM) and compares captured screens (`scenes.py`, `view.sh`, `compare.py`).
  `test/sound/opl4.c` renders logged sound chip writes as the reference and `compare.py` compares the Saturn's sound with it.
  `ymir_run.cpp` runs a disc in Ymir with scripted buttons; `ymir_saves.cpp` lists a backup memory image.

## Saturn memory map (`ld/saturn.ld`)
| Address | Use |
|---|---|
| 06000000-06003FFF | left to the console |
| 06004000 | entry |
| 06004100-06039C63 | game code, then initialised data |
| 0603A000-0605AFFF | new Saturn code |
| 0605B000 | clean copy of the initialised data, needed again when the test menu resets |
| 06060000-060B19B3 | game variables, at their arcade addresses |
| 060B2000-060CBFFF | long sound effects (another part ends at 0605AFFF) |
| up to 060CFFFF | stack; the runs so far used less than 1 KB |
| 060D0000-060E530F | stand-ins for arcade sprite RAM, palette, zoom table, video registers, controls, sound |
| 060E6000-060FFFFF | long sound effects |
| 00200000 | constants |
| 00206000 | data package, background maps left out |
| 00237000 | packed sprites |
| 0025E000-002FFFFF | the current background, without a cartridge |
| 02400000 | cartridge: title, copyright screen, logo |
| 02434000 | cartridge: item animations |
| 024AC000 | cartridge: the songs of the mode selection and the start of a game |
| 02548000-027CBFFF | cartridge: two backgrounds, the current and the next |

All hardware addresses go through the `HW_*` symbols in the layout files: 174 constants in the code.

## Worth knowing
- `on_vblank` in `src/game.c` replaces the arcade's interrupt routine. The game sets bit 0 of HW_VREGS+DD after each frame and
  waits for it to read 0. The arcade chip always reads 0. In RAM the bit stays and halves the speed, so those four
  stores are dropped (`gen.py`).
- The game also cleared 'a refresh has started' (06060030) just before waiting for it, so any frame that took too long cost a
  whole refresh. Those eight stores are dropped too (`early_clears`): the next frame then starts at once. `on_vblank` shows the last
  picture again when the game was still busy, because its sprite list may be half written.
- A player's flags are the 16 bits at 06064BA2 (player 2: +3B4): 4 = in a game, 40 = topped out. 06060022 is 1 while somebody plays.
- Before every command to the controller chip its busy flag (20100063) must be set. Without that the second processor
  stayed off in Ymir, and no background loaded.
- Lines starting with @ in `symbols.txt` name game routines that `src/game.c` replaces.
- Pictures for line clears are unpacked at start-up and stay in video memory: unpacking them when needed cost 13 refreshes.
- Without the four "RAM is good" marks that `start.s` writes at `boot_results`, the game shows a hardware error for eight seconds.
- The randomiser is seeded from an idle-time counter (0606000C), so the same inputs give different pieces when timing
  differs. The simulator pins it at 0. `FIXSEED=1` does the same in MAME, but only with `-nodrc`.
- The game reads address 0 once at start-up and ignores the result unless it is 00A1. Harmless with the Saturn's boot ROM there.
- The game's 52 stores to the sound chip are traps on the Saturn (`snd_stores` in `gen.py`, `sound_traps` in `start.s`). They fill a
  queue that `sound_update` empties once per refresh. The sound processor stays off.
- The current song comes from the game's track pointers (060B1638). The game's own song number (06064767) is cleared as soon as
  a song has started. The music clock (0606002C) waits while a song's samples load.
- Long effects wait packed in three gaps of high work RAM (`FXA`-`FXC` in `src/hw.h`) and are unpacked into four rings while they play,
  up to 7,168 samples ahead. How far a voice has got is measured with the timer, because on the MiSTer some refreshes are long.
- A voice blends its last sample with the one behind it in memory, without regard to the loop. So each ring has a copy of its first
  samples behind its end (`STRIDE` in `src/sound.c`), like the looped samples do. Without it there was a click every 8,192 samples.
- After its key goes up a voice sounds for up to 3 ms more. A voice that starts anew is therefore silenced first (`cut`), and gets its
  volume back after its key went down. Before stage 6b it could play a bit of the next note's memory in that time.
- The arcade board clocks its sound chip at 28.636 MHz, not the usual 33.8688, so all samples play at 0.8455 of the usual rate
  (`CLOCK` in `creator/sound.js`). Up to stage 6b everything was 2.9 semitones too high.
- CRACKLE counts neither of these: it only counts effects that ran out of unpacked samples.
- `cd_step` reads files while the game runs and never waits for the drive: it does one small step per refresh.
- `follows` in `src/background.c` is the order the backgrounds come in, one every 100 levels: 5 4 0 3 6 1 7 8 2 9. Nothing is read ahead
  until the wanted one is in video memory, because until then both places in the cartridge are in use.
- A background must be off the screen before the next one's cells go to video memory (three dark refreshes). Up to stage 5b the
  old one stayed on for one refresh too long and looked scrambled: another possible cause of the flicker below.
- `cd_init` asks for double speed. Mednafen's drive never raises ESEL after that command, so do not wait for it.
- With 'Speed' at 'Arcade', 06060030 counts the game steps that are due, two at most (`used_refresh` in `src/macros.inc`).
- An item starts when its number (1-19) is written to a player's 06064C10 (player 2: +3B4), the way the tests set them off.
- LATE counts refreshes in which VDP1 had not finished the last list. On the MiSTer it rose by about 1,350 in 28,600 refreshes that
  included doubles. An unfinished picture can lack its last sprites for one refresh: a possible cause of the rare flicker once seen in
  doubles on the stage 4 disc. It was not reproduced in Ymir.

## Places where the original relies on arcade memory (fixed for the Saturn)
- Drawing code reads two entries before the colour table at ROM 3B340 for empty cells (`src/fixes.s`).
- 17 stores go into tables in ROM, where they do nothing. In RAM they would change the tables, so the Saturn build drops
  them (`ROM_STORES` in `tools/layout.py`).
- Integers that look like ROM addresses but are not are listed as `NOTPTR` in `tools/gen.py`
  (34BC0 is 216000, the number of frames in an hour).

## Check results
The stages are this port's earlier builds, in order.
- `arcade.rom` is identical to the original.
- MAME, original against `moved.rom`: 36,000 frames in four runs. Video memory and sound writes are the same on every frame.
- Simulator, arcade layout against Saturn addresses (`probe.elf`): 84,000 frames in seven runs (four menu choices, two players, demo, test
  menu with reset). Same video memory, sound writes and variables. To get far, these runs clear lines and raise the level
  artificially, up to 999. The simulator also agrees with MAME on 1,061 of 1,080 distinct sprite lists in a 3,000-frame game.
- Every routine called on its own with 12 sets of arguments, from two points in play (17,904 calls): 265 calls differ. One
  example from each affected routine was traced; the causes were meaningless arguments, the colour table above, and numbers
  the comparison mistook for addresses.
- Reach: play ran 41% of the instructions, and 64% with the single calls. The rest is checked only by the static analysis.

Stage 3, all in Mednafen 1.29 with a stand-in start-up ROM, not a real Saturn or its BIOS:
- 90 captured arcade screens against the Saturn's picture: half have under about 75 of 76,800 dots visibly off (more than 24
  of 255). The worst is grey test-menu text (2,502).
- The demo plays out as in the arcade program. In play the game clock keeps exact time with the refresh counter, and
  no refresh was lost after start-up. The interrupt takes up to about 5.5 ms of 16.7 with two players.
- Boots and plays with no cartridge and with a 4 MB RAM cartridge.
- Not tried: long games at high levels on the disc itself, versus mode, staff roll. Their captured screens draw properly.

Stage 4, in Ymir 0.4.4 and Mednafen with a stand-in start-up ROM whose backup library follows public documentation:
- Three random two-player runs of 6,800 refreshes each, with versus rounds and pauses: nothing missing, no refresh lost in play.
- A ranking with a name, and a changed setting, are still there after a restart. Ymir's own reader accepts the save file.
- Saving works with the real BIOS on a MiSTer: a ranking survived a full reboot. The MiSTer writes it to its card only after
  'Save Backup RAM' in its menu, or with Autosave on when the menu opens. One earlier score was lost for a reason not found.
- MiSTer photos of the stage 4 disc: SLOW rose by 302 in 8,250 refreshes of play, and the game clock fell behind by about as much. The
  interrupt took 1.5 times as long there as in Ymir. LATE rose by about 500 on the start-up screen with circles, not in play.
- The catch-up change above, tested in Ymir with 13 ms added to a sixth of the refreshes: over 200 refreshes the game clock lost 4 frames,
  against 34 before. On a MiSTer (stage 4b) single player and doubles were reported smooth, with no flicker.

Stage 5, in Ymir 0.4.4 with a stand-in start-up ROM, against `test/sound/opl4.c` playing the same writes:
- All 41 effects, and the songs that came up in play: the same loudness, and spectra alike to 0.98 or better per half second while a song plays. The first
  notes after a song change can differ, because the old song's last notes are cut when its samples are replaced.
- Highest peak 26,570 of 32,767, in the test menu's sound test. No clipping. Nothing missing and no refresh lost in play with sound.
- Pause mutes and resumes. Name entry and the ranking work with sound on. Mednafen also plays the disc with sound.
- Stage 5 on a MiSTer: crackles at times, in the menu and when doubles starts, and SLOW 1,778 of 12,570 refreshes. The likely cause: the
  long effects were kept only two to five refreshes ahead, counted in refreshes, and read through the drive's buffer. With 45 ms
  added to every eighth refresh in Ymir, stage 5 gave the same kind of fault (median likeness 0.82), and stage 5b 0.98.
- Stage 5b: no MiSTer result yet. The counters (Z) now have a fourth line: SOUND US and DISC US, the longest time in microseconds
  in the last half second, and CRACKLE, the times a long effect ran out of unpacked samples.

Stage 6, in Ymir 0.4.4 and Mednafen 1.29 with a stand-in start-up ROM, not on a MiSTer:
- 307 arcade screens that together show 312 item pictures, all drawn: the worst has 777 of 76,800 dots visibly off.
- Item battles in play: with the cartridge nothing missing; without it the game plays on and only the animations are absent.
- Long games to level 999 with the cartridge, and to level 300 without: nothing missing, no crackle, no refresh lost in play. With the
  cartridge a new background is ready within two refreshes of being wanted.
- The simulator suite again: 84,000 frames in seven runs, the same as the arcade layout.
- Effects, doubles and pausing sound as in stage 5. A ranking survives a restart. Boots and plays in Mednafen with and without cartridge.

Stage 6b, after crackle was still heard on a MiSTer with CRACKLE at 0:
- The two faults with voices described above, found by reading the MiSTer core's SCSP source. Ymir has both too, so they can be measured:
  clicks in the run through all effects 18 before, 10 after, 13 in the reference (`test/sound/clicks.py`).
- All eight songs, 40 seconds each from the arcade's own Sound Test: spectra alike to 0.985 or better in every half second. One sample in song 3
  reaches the limit; play with music and effects peaks at about 21,000 of 32,767. The stage 5 check of 'all eight songs' was not
  one: its script never changed the song.

Stage 6c, after the Saturn recording was heard to be higher than MAME's: the clock above. `test/sound/opl4.c` had the same mistake, so the
comparisons with it before 6c could not show it. Pitch against MAME's own recording, menu and doubles music (`test/sound/pitch.py`):
2.90 semitones too high before, 0.00 after. All eight songs and the effects were compared again with the corrected reference.

The disc creator, against the stage 6c disc: the program, sprites and all sound files come out byte for byte the same. The backgrounds are converted in a new
way, 0.3 to 1.2 dB closer to the arcade's colours, in about 30 seconds instead of 10 minutes. The start-up area is new too: Sega's part comes from the user's
disc and the rest is written here. A stand-in start-up ROM ran it in Ymir and Mednafen, from just behind Sega's part.
