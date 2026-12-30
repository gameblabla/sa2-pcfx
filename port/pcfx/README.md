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

## Game code in the disc build

The disc build invokes `make -f port/pcfx/core.mk core` at the repository
root. This uses the project's asset rules and portable preprocessor, compiles
the European SA2 C sources for V810 at 256×240 and links them together into
`build/pcfx/sa2/core.o`. The relocatable object still has unresolved platform
and assembly dependencies. The final executable uses section garbage
collection to retain the reachable code and data within PC-FX RAM.

Leaf Forest uses the original foreground and background grids for both KING
scrolling and collision. The player probes call the shared terrain routine
`sub_801EC3C` through `src/terrain.c`. The host checks use the same source
and stage header. The executable still starts in the prototype loop. Calling
`AgbMain` requires additional platform services and a strategy for loading
assets by scene.

The linker resolves the act's pointers at their final RAM addresses.
The boot image excludes the sector-aligned .level and .graphics sections.
The CD build extracts them from the same ELF and appends them as level.bin
and graphics.bin. Startup reads both before video initialization. Retries
reuse those allocations. The emulator checks compare both entire banks
against the RAM dump after play. Use the CUE to boot since the program
binary alone lacks the banks.
