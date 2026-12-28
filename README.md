# Tetris The Absolute The Grandmaster 2+ S

Turn your own copy of the arcade game *Tetris: The Absolute - The Grand Master 2 Plus* into a disc image for the Sega Saturn.

**[Open the disc creator](https://johnmorgan42.github.io/tgm2-plus-s/)**

No Saturn? **[Download the Windows version](https://github.com/johnMorgan42/tgm2-plus-s/releases/tag/windows-v1)** and play your own copy on a PC.

This is an unofficial fan project, made with AI help. It is not connected with or endorsed by the owners of Tetris, Arika, Psikyo or Sega.

## What you need
- The arcade game's ROM set, `tgm2p.zip`, as the MAME emulator uses it. If your collection keeps the pictures and sound in `tgm2.zip`, you need both files.
- A disc image (`.bin` or `.iso`, track 1) of any Saturn game you own. Every Saturn disc carries a small piece of Sega's code that the console checks for. It isn't included here, so the disc creator copies it from yours.
- A current version of Edge, Chrome, Firefox or Safari.

## How to use it
1. [Open the disc creator](https://johnmorgan42.github.io/tgm2-plus-s/) in your browser. To use it offline, open `index.html` above, press **Download raw file**, and open the downloaded file instead.
2. Choose the files and press **Create the disc**. It takes about a minute.
3. Save the zip, unzip it, and keep the `.bin` and `.cue` together.
4. Open the `.cue` in a Saturn emulator, or copy both files to a MiSTer.

Everything happens on your computer. Nothing is uploaded.

Please don't share the disc image it makes. It contains the original's program, pictures and music. Whether you may copy a game you own depends on where you live.

## What you get
The arcade game itself, running on the Saturn: all its modes, doubles and versus for two players, items, music, sound effects and animated backgrounds. Settings and rankings are saved in the console's memory.

| Button | Use |
|---|---|
| D-pad | Move and drop |
| A, B, C | The arcade's three buttons |
| X | Insert a coin |
| Start | Start or join, and pause during a game |
| Z | Show the performance counters |
| L + R + Start | The arcade's test menu, with its settings |

- **4 MB RAM cartridge (optional):** gives the full 32-frame backgrounds, the item animations, and backgrounds that change at once. Without it backgrounds have 16 frames and take one to two seconds to change, and items work but their animations are not drawn.
- **Speed:** the arcade runs at 61.7 frames a second and the Saturn at about 60. In the test menu, under Game Setting, set 'Speed' to 'Arcade' to make up the difference.
- **Sound during the demo** is off, as on the arcade. The test menu can turn it on.
- **If it doesn't start properly:** hold B from power-on until the game appears to leave the saved data alone (nothing is saved then), or C to play without the RAM cartridge.
- Everything is set up for NTSC. PAL consoles have not been tried.

## Box art
![Both boxes: the Japanese-style case and the taller USA-style one](box-art/both-boxes.png)

Fan-made covers for a case of your own, marked as unofficial. They are not made, licensed or endorsed by the owners of Tetris, Arika or Sega.

| | Picture | For printing, with 3 mm bleed |
|---|---|---|
| Japanese style, 120 x 120 mm | [PNG](box-art/saturn-cover-japan.png) | [PDF](box-art/saturn-cover-japan-print.pdf) |
| USA style, 122 x 205 mm | [PNG](box-art/saturn-cover-usa.png) | [PDF](box-art/saturn-cover-usa-print.pdf) |

Print the PDFs at 100% (actual size). [`box-art/parts`](box-art/parts) has the art without text, and the logo on a see-through background.

## What is and isn't in here
There are no pictures, music or program code from the arcade game, and no Sega code. The page has this project's own Saturn code and a list of what to change in the arcade program: which addresses move, and 165 short replacements, 12 bytes at most. The program, pictures and sounds come from your ROM set.

## Tested on
This version of the game was played on a real Japanese Saturn with a SAROO and its 4 MB RAM cartridge. Discs from this page have the same program, with backgrounds and a start-up part made in a slightly different way. They were started and played in Ymir and Mednafen, with and without the cartridge, but without a console BIOS. Earlier builds were played on a MiSTer, with an occasional slight crackle in the sound.

## Building it yourself
Needs `make`, `gcc`, Python 3, Node 22 or later, and the `sh-elf` compiler (`tools/build-toolchain.sh` builds it on Ubuntu 24.04).

    make disc ROMZIP=/path/tgm2p.zip SATURN_DISC=/path/saturn-game.bin    # build/tgm2.cue
    make page ROMZIP=/path/tgm2p.zip SATURN_DISC=/path/saturn-game.bin    # index.html

[NOTES.md](NOTES.md) describes how the port works.
