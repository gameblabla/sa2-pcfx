# The green screen after the music choice (2026-12-31)

## What happened

On a console the screen stayed plain green for a while after choosing CD-DA or
CHIPTUNE, then the opening appeared.

## Why

* A HuC6261 palette word is Y8 U4 V4. `0x0000` is Y=0, U=0, V=0, and with the
  chroma zero rather than centred that is **green**. Black is `0x0088`.
* `tools/menus.py` left entry 0 of the boot menus' palette at `0x0000`. Entry 0
  is also the backdrop, which the menu tiles cover completely.
* `select_boot_option` turns the KING layers off once a choice is made. The
  backdrop then filled the screen until the opening's first picture, through the
  CD-DA start-up (TOC read) and the title's reads.

## Fix in the game

Entry 0 is `0x0088`, and `show_loading` (`port/pcfx/src/main.c`) keeps a
NOW LOADING... screen up over that time.

## For the emulator

The colour is **not** an emulator bug: pcfxemu (the toolkit's `pcfx-headless`)
drew the same green, from about frame 1254 until between frames 1300 and 1360,
on the old disc with `--no-fxbmp`, choosing CD-DA at frame 1250.

What probably differs is the duration. The console has to start the drive, read
the TOC and seek, so its wait is likely much longer than the emulator's. This
has not been measured on either a console or with a stopwatch against the
emulator. To compare, time the NOW LOADING... screen on both and tune the
emulator's drive start-up and seek delays to match.
