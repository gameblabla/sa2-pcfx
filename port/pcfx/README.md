# PC-FX Leaf Forest prototype

Set PCFX_TOOLKIT_ROOT to the toolkit checkout and PCFX_BIOS_DIR to the BIOS
file. The converter needs Python 3 and Pillow. Run these targets here.

* `make check` tests scrolling, controller masks, a jump, ring collection,
  landing, pause and restart on the host.
* `make cd && make disc-check` builds and validates build/sa2fx.cue.
  Keep both BIN files beside the CUE.
* `make boot-check pad-check play-check` runs the headless emulator.
  Each test saves a screenshot and RAM dump under build. Input starts
  at frame 1200. The camera test covers nine transitions including wrap,
  pause and reversal. The play test checks a jump, landing and ring count.

Move with Left and Right, jump with I, pause with RUN and restart with III.
SELECT toggles camera inspection. In that mode pan with the D-pad and
hold I for fast scrolling.

The disc boots directly into Act 1. The movement model is provisional. The stage CSV supplies 97 triggers that
switch between the foreground and background collision grids.
The VDC draws animated player and ring sprites. KING draws the two terrain
planes and two repeating scenery planes with uniform scrolling. Sprite
priority is fixed. Loops, other interactables, enemies, HUD, stage completion,
menus, other stages, sound and persistence are unfinished.
