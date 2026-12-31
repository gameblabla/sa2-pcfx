# Web builder

A static page that turns a player's own Sonic Advance 2 ROM (USA, Europe or
Japan) into `sa2fx.cue` and its BIN tracks. Everything runs in the browser.

## Publish

    make web ROMS="europe.gba usa.gba japan.gba"

This builds the disc, then writes `build/site`. Upload that directory's contents
to GitHub Pages. It needs the toolkit (only here, not for players), `flac`,
Python with Pillow, NumPy, SciPy and mido, and one ROM of each region to support.
Python packages in the browser come from the Pyodide CDN (jsdelivr).

`../rebuild-web.sh` does all of this from a clean tree, and retrains `icache.ld`
on the way. It deletes `build/` first.

Remake the site after any change to the game, the converters or the music.

## How it works

* `tools/pack_bundle.py` records which files the converters read, and writes each
  one as copies from a ROM plus the bytes no ROM holds. The program and the data
  track are written the same way. No compiler or linker runs in the browser.
* `py/build.py` restores those files under Pyodide and runs `../tools/*.py`
  unchanged. It checks the result against the release's SHA-1.
* `static/` adds MODE1/2352 sector coding, FLAC decoding of the CD-DA tracks
  (checked by SHA-1) and a streamed ZIP.

## What the site still carries

`build/web-bundle.report.txt` counts the bytes of each part that come from the
bundle, not the ROM. Graphics, palettes and samples come from the ROM apart from
small remainders. The bundle does carry:

* the compiled program, which is built from the decompiled game code;
* the sound effects' note data (MIDI files and voice tables), about 40 KB;
* file lists and symbol names that the converters need;
* the recomposed chiptunes, and as FLAC files the CD-DA music.
