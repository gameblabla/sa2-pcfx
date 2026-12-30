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

The disc boots directly into Act 1. The movement model is provisional. The resident act supplies 97 triggers that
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

## Resident data

The disc build links each act from core.o at 0x180000 with a limit of
0x1f8000, leaving the top 32 KiB for the stack. The linker reserves the
same range in the executable. tools/acts.py concatenates the images into
level.bin and generates a sector and byte count table in acts.h. Each
zone has three consecutive entries for Act 1, Act 2 and the boss. The
last three entries are XX, TA53 and the unused final map. These compact
indices differ from the game's four-slot level IDs.

Each record begins with eight V810 pointers to the collision header,
front and back map headers, background (null for XX), interactables,
enemies, item boxes and rings. Entity streams retain their RL encoding on disc.
The loader expands the four streams into a 64 KiB writable area. Ring
positions and layer switches come from these region tables. Host tests
compare all 96 expanded streams with the original decomp binaries.
The packer checks the map headers against the collision grids, verifies
pointer bounds and checks the stream tags.

Startup reads record zero and the separately linked graphics.bin before
video initialization. Retries reuse both allocations. Emulator checks
compare the active record and converted graphics against RAM after play.
Use the CUE to boot since the program binary alone lacks the banks.

Only Leaf Forest Act 1 has converted KING and VDC graphics. The remaining
records contain source assets. Loading a record does not switch the
renderer, spawn entities or run the game's stage transition code.
