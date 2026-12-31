# PC-FX port

Set PCFX_TOOLKIT_ROOT to the toolkit checkout and PCFX_BIOS_DIR to the BIOS
file. The asset converters (`tools/gen`) are C and need zlib; the music tools,
`icache-train` and the tests still use Python. Run these targets here.

* `make check` tests scrolling, controller masks, collision, stream copies
  and act residency on the host.
* `make -j4 acts-check` starts each of the 23 playable records through the
  controller and checks the active banks, task clock and pointers in RAM.
  Use `make check-act-22` for one archive index. This checks startup only.
* `make cd && make disc-check` builds and validates build/sa2fx.cue.
  Keep all referenced BIN files beside the CUE.
* `make -j8 boot-check title-check pad-check play-check swap-check acts-check`
  runs the headless emulator. Use one make command, since each builds the disc.
  Each test saves a screenshot and RAM dump under build. Input starts
  around frame 3795 for camera checks and 3808 for gameplay. The camera test covers nine transitions including wrap,
  pause and reversal. The play test checks a jump, landing and ring count.

Move with Left and Right and jump with I. RUN opens the game's pause menu,
whose QUIT returns to the title. SELECT opens the camera inspector, which
freezes the stage. There, pan with the D-pad (hold I to go faster), restart the act with III, and
press RUN and then Down or Up to inspect the next or previous act; RUN starts
it. SELECT closes the inspector.
This cycles through 23 resident maps, including boss arenas. Run
`make swap-check` to verify the Act 1 to Act 2 transition in emulator RAM.

A new save starts on Easy. On Easy, reaching the goal of an act with 50 rings
leads to the Special Stage, as seven special rings do. Pressing SELECT five
times at the title's "press start" unlocks every character for single player.

Multiplayer on the title is for two pads on one PC-FX, in split screen: a
256x120 view each, with a line between them. Player 1 picks the mode.

- Zone Race: both pick a runner. Once both have confirmed, or after 20 seconds,
  player 1 picks an act of any zone. First to the goal within ten minutes wins. Item
  boxes hold SA2's versus items too. The icons on the line show the progress.
- Ring Hunt: Sonic against Cream in SA2's circular Single Pak arena. Most rings
  after three minutes wins, and a hit scatters ten of the rival's rings. The
  icons on the line show the ring counts.

Arrows in the players' colors point at the rival. RUN pauses, and starts a
rematch at the end; SELECT then returns to the title. SA2's own link game runs
once per player, see `src/platform/pcfx/link.c`; `src/race.h` draws it.
`make race-check` plays both modes from pad 1. Add
`EXTRA_CFLAGS=-DPCFX_TEST_SWAP_PADS` to play the matches from pad 2, or
`-DPCFX_TEST_ONE_PAD` to let pad 1 play for both.

Every multiplayer screen fades through black (`race_dark`). The menus keep one
song, `MUS_VS_SELECT_PAK_MODE`. A CD plays one track at a time, so `m4a.c`
starts the stage music again after a fanfare such as the ring bonus. SA2 shows
trails and attack effects in single-player only; the PC-FX shows them in both
views, but a view drops the rival's trail for half a second after a late picture.

Turned sprites use offline frames at the nearest of 8 or 16 angles.
`pose_center()` places them for the angle that is drawn, about the pivot that
`TransformSprite` stored, so that tails and ears stay on the ball.

Two runners share the pose memory of one. `tools/gen/pack.c` sorts each bank by
need, and `share_poses()` in `src/race.h` loads as much of both as fits: always
every pose at 45 degree steps, and as many of the story's 22.5 degree ones as
the act and the pair leave room for.

Test discs take `EXTRA_CFLAGS`. `-DPCFX_TEST_LEVEL=n` boots into level ID n,
with character m if `-DPCFX_TEST_CHARACTER=m` is given,
`-DPCFX_TEST_RACE=n -DPCFX_TEST_RACERS=m` into a match there (-1: ring hunt)
between characters m/5 and m%5, `-DPCFX_TEST_WARP=x,y` moves player 1 there,
`-DPCFX_TEST_EFFECTS` gives both trails and plays a lap bonus at field 900,
`-DPCFX_TEST_SCENE` opens the scene picked by the buttons held at field 300
(see `PcfxStartScene`), `-DPCFX_TEST_CUTSCENE=n` plays rescue scene n, `-DPCFX_TEST_CHIP` always
plays the chiptunes and counts disc reads during a stage in `stage_reads`, and
`-DPCFX_TEST_STATS` counts dropped sprites by cause in `sprite_drops`. Remove build/main.o when the flags
change.

The original ending and credits tasks drive a centered 240×160 picture.
`tools/gen/scenes.c` packs 14 banks into `scenes.bin`, including the landing
spin at four-field intervals. Each credits sequence keeps its slides in
memory so a slide change needs no CD read. For emulator checks, combine
`-DPCFX_TEST_LEVEL=0 -DPCFX_TEST_SCENE` and hold I for the fall, II for
the landing, or both for the extra ending. SELECT with Right or Left
chooses final or extra credits. Add I to go straight to the closing cards.

A KING raster interrupt repeats the BG3 scroll bands on every field and applies
new scrolls in vertical blank with the sprite tables. It stops before any CD
access, because the BIOS polls the same chip.

The disc runs the opening tasks before the title. RUN skips the opening.
The title preloads eleven 32 KiB water phases generated from the linked
affine map and brightness gradient. Eight use upper KRAM page 0 and three
fit between the title art and ADPCM. The original task selects a phase each
frame. The converter offsets sampling only on rows that alias to a single
texel value and separates highlight luma steps. Character select uses the
tile key from each GetTiles command to select its resident VDC pose.
Menu loads retire the previous SATs and reveal the new planes at field wrap.
Tetsu blends VDC credits and scaled flare sprites over KING. During the pan,
KING BG1 draws the island above BG3 water. Once the sky covers the screen
it moves to BG3, freeing BG1 for the flare and title logo. Both VDCs hold the title atlas and share
birds, flare sprites and labels. GameStageStart creates the
original SA2 player, camera, ring, entity, intro and game stage tasks. The
intro temporarily locks control. Its controller selects an opaque KING BG0
panel from the cloud bank, then restores the stage planes during the fade.
The panel uses a fixed banner and wedge in the selected character's color.
Leaf Forest keeps a single BG3 scroll across repeated fields while BG0
scrolls the clouds independently. VDC0 draws the player and companion.
Both chips hold HUD and ring patterns. The HUD's digits are characters on
VDC1's background, which takes precedence over VDC0 and costs no sprites. Each
chip has 64 SAT entries and a budget of 16 sprite cells per line. An object
that VDC1 has no room for goes to VDC0, and is halved until its parts fit.
Rings come last. Missing frames, affine transforms and sprite limits can still
leave hazards invisible.
KING draws two terrain planes and two repeating scenery planes with uniform
scrolling. Tetsu gives both sprite layers one priority. Offline coverage masks
let the renderer clip priority 2 sprites against the front plane and priority 3
against both planes while keeping the HUD visible. Only partial overlaps use
scratch patterns. If those run out, the affected pieces are hidden for that field. Full sprite and HUD output, menus,
campaign progression, sound and persistence remain unfinished.

`port/pcfx/icache.ld` places hot functions to reduce conflicts in the
1 KB instruction cache. The trained build splits split-screen rendering,
sprite emission and ring processing into smaller passes. After changing hot code, run
`make icache-train` and then `make cd`. It traces gameplay in the emulator
(`tools/icache.py`) and takes a few minutes.

## Game code in the disc build

The disc build invokes `make -f port/pcfx/core.mk core` at the repository
root. This uses the project's asset rules and portable preprocessor, compiles
the European SA2 C sources for V810 at 256×240 and links them together into
`core.o`. The final link retains AgbMain and its reachable code and data even while
the hardware test loop owns startup. The linker checks the graphics boundary
against the sector-aligned act window.

Leaf Forest uses the original foreground and background grids for both KING
scrolling and collision. The disc runs EngineMainLoop once per iteration. The SELECT inspector
suspends task dispatch while input and VBlank processing continue. The native
renderer reads gPlayer, gCamera and the ring manager’s mutable stream after
the engine tick. Restart and manual stage selection reinitialize the task
and allocation heaps before binding the selected act.

## Resident data

The disc build links each act from core.o at 0x1a4000 with a limit of
0x1f8000, leaving the top 32 KiB for the stack. The linker reserves the
same range in the executable. tools/gen/acts.c concatenates the images into
level.bin and generates a sector and byte count table in acts.h. Each
zone has three consecutive entries for Act 1, Act 2 and the boss. The
last three entries are XX, TA53 and the unused final map. These compact
indices differ from the game's four-slot level IDs.

Each record begins with eight V810 pointers to the collision header,
front and back map headers, background (null for XX), interactables,
enemies, item boxes and rings. The packer places the four uncompressed
entity binaries directly in the act at word-aligned addresses. The V810
reads these in place, freeing the previous 64 KiB decoding buffer. Ring
positions and layer switches come from these region tables. Host tests
compare all 96 resident streams with the original decomp binaries.
The packer checks the map headers against the collision grids, verifies
pointer bounds and checks the stream lengths.

Startup loads the cloud screen and actor graphics. The player.bin directory
occupies 22 KiB at offset 24576 in the screen buffer. It indexes all
762 Sonic frames in animation IDs 0 through 90 by body tile key.
Startup stages patterns through the empty act window. VDC0 holds the
first 752 patterns and KING page 1 holds the remaining Sonic patterns
including padding. On a pose change the renderer copies up to seven
preconverted 16×16 patterns into alternating VDC0 slots. This reserves
the start of KING page 1 for graphics while audio is disabled.
Stage creation then
loads record zero. Retries reuse all three banks. Emulator checks
compare the active record and converted graphics against RAM after play.
Use the CUE to boot since the program binary alone lacks the banks.

Two more words at offsets 32 and 36 give the KING lookup address and
pattern byte count. The 4096-entry lookup maps tile and flip bits to
KING characters. Patterns follow the lookup. Both terrain planes use
the original collision metatiles, grid dimensions and palette indices.
The largest record is 344064 bytes within the 344064-byte act allocation.

The 23 populated records have static foreground patterns. The unused
final map declares 8704 tile bytes but defines four, so its two extra
words are zero and the loader rejects it. The host checks reconstruct
every referenced pattern and compare it with the original PNG.

After the terrain patterns, a 32-bit byte count for BG3 patterns
precedes 256 Tetsu colors, 4096 KING BAT words and the BG3 patterns.
The packer checks shared palette banks for conflicts. XX has no base
background and uses a transparent tile. The host checks compare the BAT
and pattern data with an independent conversion of the source PNGs.

## Screen archive

The build resolves the original tilemap table in core.o and writes IDs
94 through 380 to screens.bin. Each sector-aligned bank has eight 32-bit
fields (width, height, color depth, pattern bytes, frames, delay and two
reserved zeros), 256 Tetsu colors, one KING BAT word per cell and the
converted pattern frames. The largest bank uses 43008 bytes of a 48 KiB
slot. The player loads ID 113 for Leaf Forest clouds, 261 for the title
background, 262 for the water palette, 263 for the flare and 264 or 265
for the logo. The title packer also converts 96 and 97 to VDC credits
and draws the port's credit into the copyright notice.

The separate graphics bank contains actor graphics and HUD frames. The VDC
uses the engine’s extended OAM and tile keys for the score, timer, ring count
and lives. HUD palettes and patterns are converted offline.
Zone 3 and Zone 6 terrain animations use offline KING patterns stored after
the scenery in each act. Only changed patterns are uploaded on stage ticks.
Stage-specific scrolling, complete enemy and item rendering and
game-driven act transitions remain unfinished.

The PC-FX game uses writable tilemap and collision pointer tables.
Loading an act retires the old map pointers and binds the three new
tilemap entries at the original four-slot level ID. The full table
gDiscTilemaps is a build-time input only. Restarts use gSpawnPositions.

The original entity and ring managers copy their mutable markers from
the resident tables into the game's fixed heap. Boss ring respawns
restore the ring table without CD access. Task storage uses the original
task heap. Host tests exercise allocation, mutation, restoration and
coalescing.

Run `make game-link` to retain AgbMain and produce build/game.map for
integration work. The normal disc build also retains AgbMain.

## Object archive and audio

The European object manifest selects 7431 PNG files. Seven animations, listed in
`tools/gen/objects.c`, keep all their frames in one tall PNG, so the archive holds 7515
frames. `make frames-check` draws every frame the animation scripts can show from
both the GBA tables and these records and compares the pixels. objects.idx uses
20-byte little-endian records with three 32-bit values (original tile
index, byte offset into objects.bin and pattern size), then four 16-bit
values (animation ID, width, height and reserved zero). Each object
record contains 16 Tetsu colors and 16×16 VDC pieces in raster order.
Animation groups start on sector boundaries. The resident actor subset
is extracted from these records at build time. Each of the 23 records in actors.bin
contains a sorted tile-key directory, piece positions, Tetsu palettes and
deduplicated patterns. The packer reads each enemy stream and includes
zone-specific interactables or the boss animation range. Each bank also
contains the results headlines, character names, bonus labels, white bar
and corresponding act or zone name. End-of-act playback still needs an
in-game check. Banks also include box-break clouds, special rings, shields,
invincibility, grinding, bubbles and dust. Mirrored patterns share a slot.
The loader uses the act window as temporary storage before loading terrain.
VDC1 reserves its first 32 patterns for the HUD's map and font, 52 for shared
art and 32 for clipped copies. Up to 904 object patterns fit directly in VDC1.
Larger banks pin the first 840 and use 64 cache slots for patterns stored in
KING KRAM. `tools/gen/tiling.c` cuts every frame again into the fewest 16×16 cells,
which may start at any pixel, and joins neighbors into 32 pixel wide sprites.
Both a line's cell budget and the SATB depend on that.
The actor test checks the first boss against the 64-entry SATB limit.
The draw list and palettes occupy the screen buffer above
offset 8192. Same-act restarts retain both banks. Visible objects share the
sprite palettes left after VDC0's fixed allocations. Frame selection follows
extended OAM. Rotation and scaling still need native variants.

The PC-FX build links all 507 song identities and player assignments.
The music driver routes the music IDs to CD-DA tracks, except for the chiptunes below.
The exporter uses the original MIDI loop markers even for replacement
arrangements. The 29 unmarked cues play once. It trims leading silence
before sector alignment and keeps 5 ms of silence before the first sound
when available. The stage manager sees a pending seek as active and can restore the
act after a jingle finishes. Explicit starts seek to the beginning even
on the same track. Start-or-continue preserves an active track.
All 187 non-dummy effects and voice IDs from 102 through 333 follow
the original m4a start and stop calls. The PC-FX driver checks active
channels for continuous effects such as grinding. Effects still report
immediate completion in the portable player bookkeeping.

`tools/gen/sfx.c` reads the supplied sequences, voicegroups and AIFF files.
It builds five sector-aligned HuC6230 ADPCM banks for KING page 0 at
word 0x12000. The menu bank includes the title and character names.
Stage banks include the spoken countdown. Bank changes use the free act
window during screen loads. Playback needs no CD seeks or conversion.
Menus and regular stages run at 15,734 Hz. Music Plant uses 7,867 Hz
and shorter fades on its instruments to fit all 30 extra effects within
112 KiB. Both decoders share a clock. Rings and player samples use
separate decoders.

Four SoundBox pulse duties and two noise channels play the other tracks.
Pitch bends, triangle vibrato, gain and envelopes are computed offline at
60 Hz. Noise pitch and envelopes are approximate and release tails are
omitted. Effects sharing a channel interrupt one another. Blocking loads
stop pulse and noise playback before suspending the sequencer.

The boot menu can play the music as chiptunes instead, and a few jingles always
are, for disc space. `tools/gbasong.c` runs the decomp's own sound driver on the
host and logs every voice in every GBA frame. `tools/chip.py` turns that log into
`chip.bin`, so tempo, envelopes, bends and loops are the GBA's:

- Squares, wave and noise go to SoundBox channels 0, 1, 2 and 5.
- DirectSound samples without a pitch become ADPCM clips on both KING channels.
- Pitched samples become 32 step waves on the channels that are free. A sampled
  chord is taken apart into up to three notes: as one wave it would buzz.
- Techno Base cuts its breaks into 90 slices over five voices. These are mixed
  offline into two streams at 7.9 kHz, and its effects use that rate too.
- A song loops from the first field that is the same in the first and second
  pass, so notes that ring over the jump are kept.

No chiptune is read during a stage: a read stops the raster effects, which flattened
Hot Crater's lava, and holds the game. The songs that can follow (act clear, a boss's
second song, the time attack results, a special stage's last 30 seconds) are read
with the stage by `audio_load_ready()`. Their clips wait in spare KRAM, or in RAM
behind the act.

The SoundBox plays FXM3 with one addition, `F2`, which repeats an earlier phrase.
Clips use KRAM 0xA000 to 0x12000 (`src/kram_map.h`). An effect takes a channel and
the music returns to it. `make chip-render` writes `build/chip-render`, which plays
the songs on the host: `build/chip-render OUTDIR 0 0xff 13`.

Character unlock scenes preload four slides and five localized captions
into two 64 KiB regions of the act arena before starting their music.
The CD driver waits two ticks after reads and issues playback as soon as
the drive acknowledges a successful seek.

Run `make disc-check` here to build the disc, then `python3 tests/cdda.py`
to compare each linked track with its WAV in `music/`. Rendering requires
FluidSynth, FFmpeg, Python mido, NumPy, SciPy, soundfile and GeneralUser GS
1.471 by S. Christian Collins. Set `SA2_SF2` if the bank is installed outside
`/usr/share/soundfonts/General_User.sf2`. To force a fresh render run
`python3 tools/audio.py` for music or `make build/sfx.bin` for effects
after creating the build directory.

`make check` decodes the three ADPCM banks and checks the source AIFFs.
`make boot-check PCFX_BIOS_DIR=~/.mednafen/pcfx.rom` checks the mixed
audio from title through character selection and the Leaf Forest countdown.
The input replay is timed for the real BIOS. Cold boot the rebuilt CUE
because older save states contain the previous program and KRAM contents.
To check pulse, noise and overlapping samples through the emulator, run
the following from `port/pcfx`. The last two commands restore the game build.

```sh
touch src/main.c
make cd EXTRA_CFLAGS=-DPCFX_TEST_SFX
pcfx-headless --bios-dir ~/.mednafen/pcfx.rom --pcfx --no-fxbmp --auto-run --frames 2100 --wav build/sfx.wav build/sa2fx.cue
python3 tests/sfx_capture.py
touch src/main.c
make cd
```

`tools/remaster.py` gives `extra_midi/Techno_Base_Act_1.mid` and
`extra_midi/Techno_Base_Act_2.mid` first priority on tracks 16 and 25.
Both arrangements keep their 155 BPM tempo and pitch bends. The mix
centers the 303 and 808/909 kit and spreads the organs and synths.
Act 2's break uses the auxiliary kit on a separate channel so its
program changes leave the main drums intact. If either file is absent,
that act falls back independently to the recording below or the decomp.

Track 18 uses `music/SA2_Boss-KM.mid` for the regular boss. Its GS
arrangement uses two percussion channels. The converter routes the
Standard kit to the auxiliary preset and the Electronic kit to the drum
channel to preserve both parts without GS initialization messages.

The optional recordings in `Extra_Music/` map to these disc tracks.
The source MP3s and MIDI files stay local.

| Track | Recording | Game cue |
|---|---|---|
| 05 | Character Select [Loopable] | Character selection |
| 08 | SA Player Data | Options, including Player Data |
| 16 | Techno Base | Act 1 fallback |
| 17 | Egg Utopia | Act 1 |
| 18 | Boss Theme | Regular boss fallback |
| 31 | Sky Canyon [Boss] | Knuckles fight |
| 39 | Staff Roll | Staff credits |
| 50 | SA1-2-3 Act Clear Jingle | Normal act clear |

The plain Character Select recording is the fallback for the loopable
take. Each missing recording falls back to the previous MIDI source
(19 local arrangements and 52 decomp sequences in total).

Boss Pinch (track 32) plays its two-bar intro once and repeats the
marked 16-bar phrase five times before the final hit. Rendering the whole
sequence in one pass preserves effect tails across the four joins. The
CD player restarts the full track after about 2 minutes 13 seconds.

The build trims outer
silence from recordings, adds release time to synthesized cues, targets
−16 LUFS and aligns stereo 44.1 kHz PCM to CD sectors. `tests/cdda.py`
also checks the Boss Pinch joins and matches each active MP3 to its master.

`tools/soundfont.py` builds `build/sa2.sf2` offline using layered presets
and fixed-pitch slices from the game’s AIFF files. The bank is specific to
these MIDI assignments. Bass patches add a centered octave below the
main voice over keys 39–62. The standard and auxiliary kits add synthesized
kick, snare and hat transients. Panned, detuned saws support the leads,
brass and distortion guitar. The boss, Techno Base and Egg Utopia mixes
have separate EQ and stereo settings. Programs 108–114 hold the pitched character
selection and XX samples. Programs 123, 125 and 126 carry sample triggers.
Bank 120 holds the sampled voices for 1-Up, Final Ending, Boss Pinch and
both fallback Techno Base sequences. The ending uses filtered noise for the
opening swells. The fallback keeps the sequence's switches between voices 99–101. Its fast
slices and the Boss Pinch break use short releases to keep hits distinct.
The converter translates MP2K bend ranges to MIDI RPN 0. For the decomp
sequences it maps kit 127 to GM percussion and softens the synth's velocity
and volume curves. Each part has a separate channel for its own mix and
bend controls. Bank 0 program 127 duplicates the Standard kit with eight
additional game samples or pitched variants for non-GM triggers. Run
`python3 tests/music.py` to check note timing, kit routing and channel
allocation before rendering.

With a mounted FX-BMP, the first screen selects internal memory or card.
Use Up or Down and confirm with I or RUN. `tools/gen/menus.c` composes this
screen and the music choice from the Options backdrop, bars and lettering. Without a usable card the game
goes straight to internal memory. Use `--no-fxbmp` for scripted boots.
The choice lasts until reboot. The BIOS manages `SAVE0.DAT` and `SAVE1.DAT`
under `/SRAM/SA2` or `/CARD/SA2`, keeping the previous verified generation.
The game never formats storage or switches devices on a failed write.
Single-player results and endings save zone and character unlocks through
the original decomp save routines. Host tests check both volumes, unlocks,
short reads, a damaged record and a failed write. The
boot loop initializes the game state and reads any existing profile.
The BIOS filesystem uses an 8 KiB work area. Run `make options-check`
with `PCFX_BIOS_DIR` set to test the Options menu in an isolated emulator
save directory. The test checks visible labels, changes difficulty, time
limit, language and buttons, then boots a fresh process to check the save.

Options uses the original tasks with six language banks and separate
records and Sound Test graphics. Sound Test retains the game's unlock
condition. Its speaker uses three sizes assembled offline from the original
quadrant and pulses with the dance animation during CD playback.

## Pictures drawn for the taller screen

The GBA shows 160 lines and the PC-FX 240. True Area 53's sky is a 20 row picture
of one planet, which would repeat below. `tools/gen/terrain.c` adds ten rows of stars
taken from the picture itself, and the sky does not scroll.

The Time Attack and multiplayer menus cut a colored wedge out of a white backdrop
with a window that the GBA moves on every line. `tools/gen/menus.c` draws the 17 steps
of that sweep as KING maps with the GBA's own slopes, and the menu only selects one
(`PcfxMenuWedge()`). Menus center the original 240×160 layout.

## Safe area

CRTs hide the edges of the picture. Nothing the player has to read belongs in lines
0-13 and 224-239 or columns 0-3 and 252-255. `UI_TOP` and `UI_BOTTOM` in
`stage_ui.c` place the stage HUD, `HUD_TOP` in `actors.h` its digits on VDC1, and
`CS_UI_TOP` in `course_select.c` the zone names. The SELECT A CHARACTER banner is the
exception and touches the right edge.

## Special stages and campaign checks

Special stages fill the 256×240 picture. The perspective is the GBA's, moved down
40 lines (`SPECIAL_STAGE_VIEW_TOP`), with more sky above and more floor below. Rings
have a 1.5 times larger size for that nearer floor. The C tasks share the port's
extended OAM layout. KING BG0 uses a 1024×1024 affine BAT during
play. The two halves of its microprogram fetch characters and BAT entries
from opposite KRAM banks. KING shows the floor and nothing else: changing its mode
or addresses at the horizon spoils a line on a console, so the sky is VDC0's
background. A raster interrupt at the horizon starts the timer at one interrupt per
scanline. `src/floor.S`, after FE_game's handler, then copies one prepared row
per line to KING: the matrix A, B, C and D, while scroll and center stay fixed.
B and D carry the row's start with its fraction. Rounded to whole texels, as on
the GBA, the edges of the near rows were off by up to six pixels. The world task
writes those rows (8 bytes a line) straight into a double buffer in
the inactive player directory. Its depth products are computed once per stage.
VBlank swaps the buffers, and a table repeats if a tick ever misses a field.
A rotated BG0 takes every KRAM slot during the picture, which makes one KRAM
read cost some 160 clocks. Sprite patterns outside VDC1 therefore come from the
scene bank in RAM. Special stages run one game tick per field.
The intro and results use the scene renderer without its black frame.

The special-stage scene banks contain character poses, eight sizes of rings,
twelve of the guard robot, shadows, sparkles and sixteen arrow directions. The
sizes are scaled offline (`ROBOT_SIZES` and `RING_SIZES` in `tools/gen/scenes.c`), and
mirrored poses share their twin's patterns. The large robots stay in VDC1.
The sky and floor share Tetsu's background palette. The final 50 KiB of the act
window stages a zone's record from scenes.bin: palette, floor and sky.

Every special stage asks for 100 rings instead of the GBA's 300
(`gSpecialStageScoreTargets`). The jingles for reaching them and for the emerald are
chiptunes in CD-DA mode too. They are loaded with the stage, so they need no CD read:
the stage's track runs on in silence under the first, and the drive already seeks to
the music that follows (`PcfxAudioCue`).

Run these from port/pcfx with pcfx-headless on PATH. The emulator tests
use temporary save directories. Pass --bios to override ~/.mednafen/pcfx.rom.
`python3 tests/run.py` runs and jumps through Leaf Forest on the normal disc and
fails if more than 6 of 1245 pictures are missed. It also runs through the Leaf
Forest boss and both Hot Crater acts, allows 4 missed pictures in 599 fields, and
checks that their title cards appear. With `--drops`, on a PCFX_TEST_STATS disc, it
plays all nine bosses and fails if any part of a sprite but a ring is dropped. With `--colors`, on
the PCFX_TEST_CAMPAIGN disc, it compares the sprite palettes after an act change.
Touching main.c forces the changed test flags into the next disc.

```sh
touch src/main.c
make cd EXTRA_CFLAGS='-DPCFX_TEST_SCENE -DPCFX_TEST_LEVEL=0'
python3 tests/special.py

touch src/main.c
make cd EXTRA_CFLAGS=-DPCFX_TEST_CAMPAIGN
python3 tests/campaign.py

touch src/main.c
make cd EXTRA_CFLAGS='-DPCFX_TEST_CAMPAIGN -DPCFX_TEST_CHIP'
python3 tests/campaign.py

touch src/main.c
make cd EXTRA_CFLAGS='-DPCFX_TEST_CAMPAIGN -DPCFX_TEST_LEVEL=29 -DPCFX_TEST_UNLOCK'
python3 tests/campaign.py --extra

touch src/main.c
make cd EXTRA_CFLAGS=-DPCFX_TEST_STATS
python3 tests/run.py --drops

touch src/main.c
make check cd
make disc-check
```

The campaign check injects results after 230 ticks in each act and pulses
confirm through transitions. It checks all 22 main-route stage IDs, seven
course screens, three rescues, the ending, credits, message and return to
title. The extra check starts at True Area 53 with a completed profile.
These tests do not establish controller-only clearability or emerald collection.
The separate special-stage check drives and turns in every zone, fails if more
than one field passes without a game tick, and checks the capture and return
path.

Each CD-DA track ends in 40 sectors of silence, and the drive is told to stop in the
second of them (`PAD` in `tools/remaster.py`, `TAIL` in `src/cdda.c`). A drive that
stops early or late then neither cuts a sounding note nor plays the next track.

`src/cdda.c` is libgamefx's music manager with Rusty's hand-over: a command
goes to the drive in steps, so asking for the disc position misses no field.

The pause menu's second palette, with CONTINUE and QUIT swapped, is made offline by
`tools/gen/actors.c`. Course select finds its frames by the tile key, as character select
does, so that a new path grows dot by dot.

Every screen fades its sprites with its backgrounds, as `BLDCNT` asks. Base colors
stay in `sprite_pal` and `menu_pal`, and the faded copies are written in vertical
blank. So is a stage's fade-in, whose planes start black because their scroll only
arrives a field after them. The engine no longer copies tilemaps to the GBA screen blocks, which the
port never shows. `src/memory.c` replaces the SDK's byte-wise memset and memcpy.

## Speed and memory

The decomp is compiled with `-fwrapv`, as agbcc's integers wrap and the game counts on
it. Without it clang took `CalcRoboCollision` for 0 or 1 and dropped the division by
it, so the special stages' robot threw the player across the map.

A stage tick has one field, some 358,000 cycles. A tick that runs over starts the
next one at once, so one picture repeats and the clock keeps its pace.
`src/raster.S` writes the BG3 scroll bands from a raw raster interrupt, which the
Hot Crater heat haze takes on every second line. Vertical blank goes on to
`raster_blank()`. Sprite palettes that change during play are queued for it too,
since a palette write inside the picture shows as dots.

Sprites that do not fit on VDC1 are copied to VDC0. The two pattern banks alternate
and keep their contents, so a sprite that was already copied costs nothing
(`arena_take()` in `src/sat.h`). `tools/gen/acts.c` marks the terrain tiles that can
hide a sprite in bit 15 of the tile lookup.

`LOW_RAM` puts a table in the 30 KB below the program, from 0x400 to 0x7BC0. The
special stage floor and the BIOS use what follows. `core.mk` builds the files that
run every tick with -O2 and menus, cutscenes and multiplayer with -Oz. `COLD` in
`src/memory.h` does the latter for a single function.
