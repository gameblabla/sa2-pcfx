NAME := sa2fx
CORE := ../../build/pcfx/sa2/core.o
OBJECTS := build/main.o build/pe_soundbox.o build/backup.o build/floor.o build/raster.o build/cdda.o build/memory.o $(CORE)
DISC_TITLE := LEAF FOREST
PCFX_TOOLKIT_ROOT ?= $(HOME)/Documents/DEV/pcfx_toolchain
INCLUDES := -I$(PCFX_TOOLKIT_ROOT)/examples/game-demo-common
CDDA_DIR := music
# The toolkit binary keeps only the first 64 directory entries before sorting.
# Build its large-game linker locally with room for all tracks after 01 and 02.
CDLINK := build/pcfx-cdlink
CDLINK_SRC := $(PCFX_TOOLKIT_ROOT)/tools/large-game/pcfxtools
APPEND := build/level.bin build/graphics.bin build/screens.bin build/objects.bin build/objects.idx build/player.bin build/actors.bin build/title.bin build/charsel.bin build/coursesel.bin build/menus.bin build/scenes.bin build/sfx.bin build/race.bin build/chip.bin
LBA_DEFINE := BINARY_LBA_LEVEL_BIN
include $(PCFX_TOOLKIT_ROOT)/scripts/pcfx-rules.mk
# Low RAM tables end below the special stage floor's page at 0x7BC0.
LDFLAGS := -Tresident.ld $(LDFLAGS) --defsym __zdalimit=0x7BC0 --gc-sections --undefined=_AgbMain
$(ELF): resident.ld
cd: build/pcfx-cdlink
build/pcfx-cdlink: $(CDLINK_SRC)/pcfx-cdlink.c $(CDLINK_SRC)/boot.h | build
	sed 's/^#define MAX_WAV_FILES 64$$/#define MAX_WAV_FILES 97/' $< > build/pcfx-cdlink.c
	cc -O2 -I$(CDLINK_SRC) build/pcfx-cdlink.c -o $@

boot: $(APPEND)
$(PROGRAM): OBJCOPY += --remove-section=.graphics
build/graphics.bin: $(ELF)
	$(OBJCOPY) -O binary --only-section=.graphics $< $@
build/acts.h build/level.bin &: tools/acts.py $(wildcard ../../data/sa2/maps/*/*/tilemaps/fg/tileset_anim.4bpp) resident.ld tools/terrain.py tools/scenery.py tools/pack.py $(wildcard ../../data/sa2/maps/*/*/tilemaps/*/palette.pal) $(wildcard ../../data/sa2/maps/*/*/entities/*.bin) $(wildcard ../../multi_boot/collect_rings_assets/tilemaps.bin ../../multi_boot/collect_rings_assets/maps/*.4bpp) $(CORE) | build
	python3 $< $(CORE) $(LD)
build/screens.h build/screens.bin &: tools/screens.py tools/terrain.py tools/pack.py $(CORE) | build
	python3 $< $(CORE) $(LD)
build/title.h build/title.bin &: tools/title.py tools/waves.py build/screens.bin build/objects.bin build/objects.idx
	python3 tools/title.py
build/charsel.h build/charsel.bin &: tools/charsel.py build/objects.bin build/objects.idx
	python3 tools/charsel.py
build/coursesel.h build/coursesel.bin &: tools/coursesel.py tools/pack.py $(wildcard ../../graphics/sa2/obj_palettes/pal_18[2-6].pal) build/objects.bin build/objects.idx
	python3 tools/coursesel.py
build/menus.h build/menus.bin &: tools/menus.py tools/pack.py tools/objects.py ../../graphics/sa2/obj_palettes/pal_698.pal ../../graphics/sa2/obj_palettes/pal_699.pal build/objects.bin build/objects.idx build/screens.h build/screens.bin
	python3 tools/menus.py
build/scenes.h build/scenes.bin &: ../../src/game/sa2/special_stage/data.c tools/scenes.py tools/actors.py tools/pack.py build/screens.bin build/objects.bin build/objects.idx ../../src/game/sa2/cutscenes/final_ending_land.c ../../src/game/sa2/cutscenes/extra_ending_fall.c
	python3 tools/scenes.py
SA2_SF2 ?= /usr/share/soundfonts/General_User.sf2
export SA2_SF2
AUDIO_SOURCES := $(wildcard ../../music/*.mid ../../sound/sa2/songs/midi/*.mid ../../sound/sa2/voicegroups/*.inc \
    ../../sound/sa2/direct_sound_samples/*.aif ../../sound/sa2/direct_sound_samples/*/*.aif ../../sound/shared/direct_sound_samples/*.aif)
# Quote spaces in the optional replacement filenames for GNU make.
EXTRA_MUSIC := $(wildcard ../../Extra_Music) $(shell find ../../Extra_Music -maxdepth 1 -name '*.mp3' 2>/dev/null | sed 's/ /\\ /g')
build/audio_map.h: $(wildcard ../../extra_midi ../../extra_midi/Techno_Base_Act_*.mid) $(EXTRA_MUSIC) ../../sound/shared/direct_sound_samples/sfx/ring.aif tools/audio.py tools/remaster.py tools/soundfont.py $(SA2_SF2) \
    ../../sound/sa2/song_table.inc ../../sound/sa2/direct_sound_data.inc $(AUDIO_SOURCES) | build
	python3 tools/audio.py
build/sfx.h build/sfx.bin &: tools/sfx.py ../../sa2_songs.mk ../../sound/sa2/song_table.inc \
    ../../sound/sa2/direct_sound_data.inc $(AUDIO_SOURCES) ../../sound/sa2/songs/se_291.s \
    $(wildcard ../../sound/shared/direct_sound_samples/sfx/*.aif ../../sound/shared/direct_sound_samples/voices/cheese/*.aif \
    ../../sound/sa2/direct_sound_samples/voices/announcer/*.aif) | build
	python3 tools/sfx.py
# The chiptunes are what SA2's own sound driver does on this machine: the decomp's
# driver with its SDL build's songs and samples, logged field by field.
SDL_SOUND := ../../build/sdl/sa2
build/gba-sound: $(AUDIO_SOURCES) ../../sound/sa2/song_table.inc | build
	$(MAKE) -C ../.. PLATFORM=sdl $(patsubst ../../%,%,$(SDL_SOUND)/data/sa2/sound_data.o) \
	    $(patsubst ../../sound/%.mid,build/sdl/sa2/sound/%.o,$(wildcard ../../sound/sa2/songs/midi/*.mid)) \
	    $(patsubst ../../sound/%.s,build/sdl/sa2/sound/%.o,$(wildcard ../../sound/sa2/songs/*.s))
	touch $@
build/gbasong: tools/gbasong.c build/gba-sound ../../src/platform/shared/audio/m4a_sound_mixer.c ../../src/platform/shared/audio/cgb_audio.c ../../src/lib/m4a/m4a.c
	cd ../.. && cc -O2 -w -iquote include -DEUROPE -DGAME=GAME_SA2 -DPLATFORM_GBA=0 -DPLATFORM_SDL=1 -DPLATFORM_WIN32=0 \
	    -DCPU_ARCH_X86=0 -DCPU_ARCH_ARM=0 -DPORTABLE=1 -DDEBUG=0 -Wl,--gc-sections -ffunction-sections -fdata-sections -no-pie \
	    port/pcfx/tools/gbasong.c src/platform/shared/audio/m4a_sound_mixer.c src/lib/m4a/m4a.c src/lib/m4a/m4a_tables.c \
	    libagbsyscall/libagbsyscall.c -DL_CpuSet=1 build/sdl/sa2/data/sa2/sound_data.o $$(find build/sdl/sa2/sound -name '*.o') -o port/pcfx/$@
build/king-adpcm-beam: $(PCFX_TOOLKIT_ROOT)/tools/rainbow/king_adpcm_beam.c | build
	cc -O3 $< -o $@ -lm
build/chip.h build/chip.bin &: tools/chip.py tools/fxm3.py tools/remaster.py build/gbasong build/king-adpcm-beam
	python3 tools/chip.py
build/main.o: build/chip.h src/chip_pcm.h src/pe_soundbox.h
build/pe_soundbox.o: src/pe_soundbox.h
build/main.o: build/sfx.h src/kram_map.h
build/main.o: build/title.h src/title.h build/charsel.h src/charsel.h build/coursesel.h src/coursesel.h build/menus.h src/menus.h build/audio_map.h src/audio.h
build/actors.h build/actors.bin &: tools/actors.py tools/tiling.py build/acts.h build/objects.bin build/objects.idx
	python3 tools/actors.py
build/main.o: build/scenes.h src/scene.h src/cutscene.h src/sat.h src/actors.h
build/main.o: build/actors.h src/objects.h src/occlusion.h src/patterns.h src/kram_map.h src/effects.h src/special.h ../../include/platform/pcfx/special.h
build/main.o: build/acts.h src/stage_bank.h src/entities.h build/screens.h
build/main.o: CFLAGS += -I../../include/constants/sa2
build/main.o: CFLAGS += -DPCFX_DISC $(EXTRA_CFLAGS)
.PHONY: FORCE
$(CORE): FORCE
	$(MAKE) -C ../.. -f port/pcfx/core.mk core PCFX_TOOLKIT_ROOT="$(PCFX_TOOLKIT_ROOT)"


LEAF := ../../data/sa2/maps/zone_1/act_1/tilemaps
build/objects.bin build/objects.idx &: tools/objects.py tools/pack.py ../../graphics/sa2/obj_tiles_4bpp.inc $(wildcard ../../graphics/sa2/obj_tiles/4bpp/*/*.png) | build
	python3 tools/objects.py
build/leaf.h build/player.bin &: tools/pack.py tools/tiling.py build/objects.idx build/objects.bin $(wildcard $(LEAF)/*/*) | build
	python3 $< $(LEAF) build/leaf.h
build/race.bin build/race.h &: tools/race.py tools/pack.py tools/tiling.py build/objects.bin build/objects.idx
	python3 tools/race.py
build/main.o: build/race.h src/race.h build/leaf.h src/world.h src/input.h src/play.h src/actors.h src/sat.h
# Place the hot code so that it does not evict itself from the 1 KB icache.
# Retrain after changing hot code, then `make cd` relinks with the new icache.ld.
.PHONY: icache-train
icache-train: cd
	python3 tools/icache.py "$(PCFX_TOOLKIT_ROOT)" "$(PCFX_BIOS_DIR)"

.PHONY: check
check: build/sfx.h build/sfx.bin build/title.bin build/charsel.bin build/actors.bin build/leaf.h build/acts.h build/level.bin build/screens.bin host-terrain
	cd ../.. && cc $(HOST_FLAGS) -isystem $(PCFX_TOOLKIT_ROOT)/toolchain/sdk/include port/pcfx/tests/backup.c port/pcfx/src/backup.c src/game/sa2/save.c src/malloc_ewram.c -Wl,--gc-sections -o $(HOST_DIR)/check-backup
	build/check-backup
	cd ../.. && cc $(HOST_FLAGS) -iquote build/pcfx/sa2 port/pcfx/tests/audio.c src/lib/m4a/m4a.c -Wl,--gc-sections -o $(HOST_DIR)/check-audio
	build/check-audio
	PYTHONPATH=tools python3 tests/check_sfx.py
	cd ../.. && cc $(HOST_FLAGS) -O2 port/pcfx/tests/tasks.c src/task.c -Wl,--gc-sections -o $(HOST_DIR)/check-tasks
	build/check-tasks
	cd ../.. && cc $(HOST_FLAGS) -DL_CpuSet=1 -DL_CpuFastSet=1 -DL_ArcTan2=1 -DL_Sqrt=1 port/pcfx/tests/syscalls.c libagbsyscall/libagbsyscall.c -o $(HOST_DIR)/check-syscalls
	build/check-syscalls
	cc -std=c11 -Wall -Werror -Ibuild -Isrc tests/world.c build/map.o -Wl,--gc-sections -o build/check
	build/check
	cc -std=c11 -Wall -Werror -Isrc -isystem $(PCFX_TOOLKIT_ROOT)/toolchain/sdk/include tests/pad.c -o build/pad
	build/pad
	cc -std=c11 -Wall -Werror -Ibuild -Isrc -isystem $(PCFX_TOOLKIT_ROOT)/toolchain/sdk/include tests/play.c build/ewram.o build/spawn.o build/map.o build/terrain.o build/collision.o -Wl,--gc-sections -o build/check-play
	build/check-play
	cc -std=c11 -Wall -Werror -ffunction-sections -Ibuild -Isrc tests/residency.c -Wl,--gc-sections -o build/check-residency
	build/check-residency
	cd ../.. && cc $(HOST_FLAGS) -iquote src -O1 -w port/pcfx/tests/lava.c src/trig.c -Wl,--gc-sections -o $(HOST_DIR)/check-lava
	build/check-lava
	python3 tests/terrain.py
	python3 tests/screens.py
	python3 tests/objects.py
	python3 tests/actors.py
	python3 tests/race_memory.py
	cc -std=c11 -Wall -Werror -Isrc tests/patterns.c -o build/check-patterns
	build/check-patterns
	cc -std=c11 -Wall -Werror -Isrc -Ibuild -ffunction-sections -Wl,--gc-sections tests/sat.c -o build/check-sat
	build/check-sat
	cc -std=c11 -Wall -Werror -Isrc tests/effects.c -o build/check-effects
	build/check-effects

.PHONY: boot-check
boot-check: cd
	python3 tests/saves.py build/story-save
	$(PCFX_TOOLKIT_ROOT)/toolchain/bin/pcfx-headless --bios-dir "$(PCFX_BIOS_DIR)" --pcfx --no-fxbmp --auto-run --save-dir build/story-save --frames 3400 --commands tests/story.txt --wav build/boot.wav --screenshot build/test.png --dump ram build/test.ram build/sa2fx.cue
	python3 tests/boot.py
	python3 tests/announcer.py build/boot.wav

.PHONY: pad-check
pad-check: cd build/pad.txt
	python3 tests/saves.py build/story-save
	$(PCFX_TOOLKIT_ROOT)/toolchain/bin/pcfx-headless --bios-dir "$(PCFX_BIOS_DIR)" --pcfx --no-fxbmp --auto-run --save-dir build/story-save --frames 4000 --commands build/pad.txt --screenshot build/pad.png --dump ram build/pad.ram build/sa2fx.cue
	python3 tests/boot.py pad
.PHONY: play-check
play-check: cd build/play.txt
	python3 tests/saves.py build/story-save
	$(PCFX_TOOLKIT_ROOT)/toolchain/bin/pcfx-headless --bios-dir "$(PCFX_BIOS_DIR)" --pcfx --no-fxbmp --auto-run --save-dir build/story-save --frames 3920 --commands build/play.txt --screenshot build/jump.png --dump ram build/jump.ram build/sa2fx.cue
	python3 tests/boot.py jump
	python3 tests/saves.py build/story-save
	$(PCFX_TOOLKIT_ROOT)/toolchain/bin/pcfx-headless --bios-dir "$(PCFX_BIOS_DIR)" --pcfx --no-fxbmp --auto-run --save-dir build/story-save --frames 4258 --commands build/play.txt --screenshot build/play.png --dump ram build/play.ram build/sa2fx.cue
	python3 tests/boot.py play

HOST_FLAGS := -iquote include -DPORTABLE=1 -DPLATFORM_PCFX=1 -DGAME=GAME_SA2 -DEUROPE -ffunction-sections -fdata-sections
HOST_MAP := data/sa2/maps/zone_1/act_1/tilemaps/fg/header.c
HOST_TERRAIN := src/game/shared/stage/terrain_collision.c
HOST_DIR := port/pcfx/build
.PHONY: host-terrain
host-terrain: $(CORE)
	cd ../.. && cc $(HOST_FLAGS) -c src/malloc_ewram.c -o $(HOST_DIR)/ewram.o
	cd ../.. && cc $(HOST_FLAGS) -E $(HOST_MAP) -o $(HOST_DIR)/map.i
	cd ../.. && tools/preproc/preproc $(HOST_DIR)/map.i sdl "" > $(HOST_DIR)/map.c
	cd ../.. && cc $(HOST_FLAGS) -c $(HOST_DIR)/map.c -o $(HOST_DIR)/map.o
	cd ../.. && cc $(HOST_FLAGS) -c $(HOST_TERRAIN) -o $(HOST_DIR)/collision.o
	cd ../.. && cc $(HOST_FLAGS) -c port/pcfx/src/terrain.c -o $(HOST_DIR)/terrain.o
	cd ../.. && cc $(HOST_FLAGS) -c src/game/sa2/stage/spawn_positions.c -o $(HOST_DIR)/spawn.o

# Retain the entire game entry point so unresolved services and RAM
# collisions are visible even while the boot disc exercises a smaller path.
.PHONY: game-link
game-link: $(OBJECTS) $(LDSCRIPT) resident.ld
	$(LD) $(LDFLAGS) -u _AgbMain --error-limit=0 $(OBJECTS) $(LIBS) -o build/game.elf -Map build/game.map

.PHONY: swap-check
swap-check: cd build/swap.txt
	python3 tests/saves.py build/story-save
	$(PCFX_TOOLKIT_ROOT)/toolchain/bin/pcfx-headless --bios-dir "$(PCFX_BIOS_DIR)" --pcfx --no-fxbmp --auto-run --save-dir build/story-save --frames 3790 --commands build/swap.txt --screenshot build/swap.png --dump ram build/swap.ram --dump state build/swap.state build/sa2fx.cue
	python3 tests/boot.py swap

ACT_CHECKS := $(addprefix check-act-,0 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22)
.PHONY: acts-check $(ACT_CHECKS)
acts-check: $(ACT_CHECKS)
$(ACT_CHECKS): cd
	python3 tests/act.py "$(PCFX_TOOLKIT_ROOT)/toolchain/bin/pcfx-headless" "$(PCFX_BIOS_DIR)" $(@:check-act-%=%)

build/%.txt: tests/story.txt tests/%.txt | build
	cat $^ > $@

.PHONY: title-check
title-check: cd
	python3 tests/saves.py build/story-save
	@for pair in press:1900 mode:2000 single:2060; do \
	    $(PCFX_TOOLKIT_ROOT)/toolchain/bin/pcfx-headless --bios-dir "$(PCFX_BIOS_DIR)" --pcfx --no-fxbmp --auto-run --save-dir build/story-save --frames $${pair#*:} --commands tests/story.txt --screenshot build/$${pair%:*}.png build/sa2fx.cue || exit 1; \
	done
	python3 tests/title.py

.PHONY: frames-check
frames-check: cd
	python3 tests/frames.py

.PHONY: race-check
race-check: cd
	python3 tests/race.py "$(PCFX_TOOLKIT_ROOT)/toolchain/bin/pcfx-headless" "$(PCFX_BIOS_DIR)" $(if $(findstring -DPCFX_TEST_SWAP_PADS,$(EXTRA_CFLAGS)),1,0)

.PHONY: options-check
options-check: cd
	python3 tests/options.py "$(PCFX_TOOLKIT_ROOT)/toolchain/bin/pcfx-headless" "$(PCFX_BIOS_DIR)"

.PHONY: chip-check
check: chip-check
chip-check: build/chip.h build/chip.bin
	cc -std=c11 -O2 -Wall -Werror -DPE_HOST_TEST -Isrc -Ibuild tests/chip.c src/pe_soundbox.c -o build/check-chip
	build/check-chip

# Plays the chiptunes into WAV files: build/chip-render OUTDIR 0 0xff [SONGS]
.PHONY: chip-render
chip-render: build/chip.h build/chip.bin
	cc -O3 -std=gnu11 -DPE_HOST_TEST -Isrc -Ibuild tests/chip_render.c src/pe_soundbox.c -o build/chip-render -lm

# The static web builder. Players supply their own ROM; see web/README.md.
ROMS ?= ../../../sa2_europe.gba
SITE ?= build/site
.PHONY: web
web: cd
	python3 web/tools/make_site.py $(SITE) $(ROMS)
