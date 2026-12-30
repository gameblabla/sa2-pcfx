NAME := sa2fx
OBJECTS := build/main.o
DISC_TITLE := LEAF FOREST
PCFX_TOOLKIT_ROOT ?= $(HOME)/Documents/DEV/pcfx_toolchain
INCLUDES := -I$(PCFX_TOOLKIT_ROOT)/examples/game-demo-common
CDDA_DIR := music
include $(PCFX_TOOLKIT_ROOT)/scripts/pcfx-rules.mk

LEAF := ../../data/sa2/maps/zone_1/act_1/tilemaps
build/leaf.h: tools/pack.py $(LEAF)/../entities/rings.csv $(LEAF)/../entities/interactables.csv $(foreach anim,0000 0004 0009 0726,$(wildcard ../../graphics/sa2/obj_tiles/4bpp/anim_$(anim)/*.png)) $(wildcard ../../data/sa2/tilemaps/stage_1_bg_0_copy/*) $(wildcard $(LEAF)/*/*) | build
	python3 $< $(LEAF) $@
build/main.o: build/leaf.h src/world.h src/input.h src/play.h src/actors.h
.PHONY: check
check: build/leaf.h
	cc -std=c11 -Wall -Werror -Ibuild -Isrc tests/world.c -o build/check
	build/check
	cc -std=c11 -Wall -Werror -Isrc -isystem $(PCFX_TOOLKIT_ROOT)/toolchain/sdk/include tests/pad.c -o build/pad
	build/pad
	cc -std=c11 -Wall -Werror -Ibuild -Isrc -isystem $(PCFX_TOOLKIT_ROOT)/toolchain/sdk/include tests/play.c -o build/check-play
	build/check-play

.PHONY: boot-check
boot-check: cd
	$(PCFX_TOOLKIT_ROOT)/toolchain/bin/pcfx-headless --bios-dir "$(PCFX_BIOS_DIR)" --pcfx --auto-run --frames 1400 --screenshot build/test.png --dump ram build/test.ram build/sa2fx.cue
	python3 tests/boot.py

.PHONY: pad-check
pad-check: cd
	$(PCFX_TOOLKIT_ROOT)/toolchain/bin/pcfx-headless --bios-dir "$(PCFX_BIOS_DIR)" --pcfx --auto-run --frames 1400 --commands tests/pad.txt --screenshot build/pad.png --dump ram build/pad.ram build/sa2fx.cue
	python3 tests/boot.py pad
.PHONY: play-check
play-check: cd
	$(PCFX_TOOLKIT_ROOT)/toolchain/bin/pcfx-headless --bios-dir "$(PCFX_BIOS_DIR)" --pcfx --auto-run --frames 1400 --commands tests/play.txt --screenshot build/play.png --dump ram build/play.ram build/sa2fx.cue
	python3 tests/boot.py play
