# Web builder

A static page that turns a player's own Sonic Advance 2 ROM (USA, Europe or
Japan) into `sa2fx.cue` and its BIN tracks. Everything runs in the browser, as
WebAssembly built from the same C sources that `make cd` uses.

## Publish

    make web ROMS="europe.gba usa.gba japan.gba"
    make web-check ROMS="europe.gba usa.gba japan.gba"   # needs Node

This builds the disc, then writes `build/site`. Upload that directory's contents
to GitHub Pages. It needs the toolkit (only here, not for players), `flac`,
zlib, a clang that targets wasm32 with `wasm-ld`, and one ROM of each region to
support. The page loads nothing from other hosts.

`../rebuild-web.sh` does all of this from a clean tree, and retrains `icache.ld`
on the way. It deletes `build/` first.

Remake the site after any change to the game, the converters or the music.

## How it works

* `tools/gen/` holds the asset converters. Natively they are `build/pcfxgen`;
  for the browser they are `convert.wasm`, with files kept in memory. They use
  no libm and no fused floating point, so both give the same bytes.
* `pcfxgen site` (`tools/gen/packer.c`) records which files the converters
  read, and writes each one as copies from a ROM plus the bytes no ROM holds.
  The program and the data track are written the same way. No compiler or
  linker runs in the browser.
* `tools/gen/web.c` restores those files from the player's ROM, runs the
  converters and checks the data track against the release's SHA-1.
* `tools/gen/disc.c` decodes the FLAC music, adds MODE1/2352 sector coding and
  computes CRCs. Workers do this while the converters run.
* `static/` is the page: downloads, workers and a streamed ZIP. Each track is
  checked against its SHA-1.

## What the site still carries

`pcfxgen site` prints, for each part, how many bytes come from the bundle and
not the ROM. Graphics, palettes and samples come from the ROM apart from small
remainders. The bundle does carry:

* the compiled program, which is built from the decompiled game code;
* the sound effects' note data (MIDI files and voice tables), about 40 KB;
* file lists and symbol names that the converters need;
* the recomposed chiptunes, and as FLAC files the CD-DA music.
