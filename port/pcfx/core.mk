PLATFORM := pcfx
GAME_REGION := EUROPE
include Makefile
C_OBJS += $(OBJ_DIR)/terrain.o
SOURCE = $(patsubst $(OBJ_DIR)/%,%,$(@:.o=.c))
$(OBJ_DIR)/terrain.o: FXFLAGS += -DPCFX_DISC
$(OBJ_DIR)/terrain.o: SOURCE := port/pcfx/src/terrain.c
$(OBJ_DIR)/terrain.o: port/pcfx/src/terrain.c port/pcfx/src/play.h $(C_HEADERS)
PCFX_TOOLKIT_ROOT ?= $(HOME)/Documents/DEV/pcfx_toolchain
FX := $(PCFX_TOOLKIT_ROOT)/toolchain
LLVM := $(FX)/v810-llvm/bin
# The game counts on integers that wrap, as CalcRoboCollision's square root does.
FXCC := $(LLVM)/clang --target=v810-unknown-pcfx -fwrapv -isystem $(FX)/v810-sysroot/include
FXFLAGS := -iquote include -DEUROPE -DGAME=GAME_SA2 -DPORTABLE=1 -DPLATFORM_PCFX=1 -DPLATFORM_GBA=0 -DPLATFORM_SDL=0 -DPLATFORM_WIN32=0 -DCPU_ARCH_X86=0 -DCPU_ARCH_ARM=0
# What runs every tick is built for speed, and what runs once a screen for size.
HOT := src/platform/pcfx/link.c src/sprite.c src/core.c src/task.c src/background.c src/platform/shared/dma.c port/pcfx/src/terrain.c \
	$(addprefix src/game/shared/stage/,terrain_collision.c rings_manager.c entities_manager.c camera.c rings_scatter.c) \
	src/game/sa2/stage/stage_ui.c src/game/sa2/stage/backgrounds/%
COLD := src/game/sa2/ui/% src/game/sa2/cutscenes/% src/game/sa2/multiplayer/% src/game/shared/multiplayer/% \
	src/game/shared/collect_rings/% src/game/sa2/options_screen.c src/game/sa2/title_screen.c src/game/sa2/sound_test.c \
	src/game/sa2/save.c src/lib/% src/multi_% src/sio32_% src/game/shared/stage/mp_% src/game/shared/stage/pause_menu.c \
	src/game/shared/stage/stage.c src/game/sa2/special_stage/ui.c
.PHONY: core
core: $(OBJ_DIR)/core.o
$(OBJ_DIR)/core.o: $(C_OBJS)
	@$(LLVM)/ld.lld -r -o $@ $^
	$(LLVM)/llvm-size $@
$(filter-out $(OBJ_DIR)/terrain.o,$(C_OBJS)): $(C_BUILDDIR)/%.o: src/%.c
$(C_OBJS): port/pcfx/core.mk
	@mkdir -p $(@D)
	@$(FXCC) $(FXFLAGS) -E $(SOURCE) -o $(@:.o=.i)
	@$(PREPROC) $(@:.o=.i) sdl "" > $(@:.o=.c)
	@$(FXCC) $(if $(filter $(HOT),$(SOURCE)),-O2,$(if $(filter $(COLD),$(SOURCE)),-Oz,-Os)) -ffunction-sections -fdata-sections -std=gnu99 -c $(@:.o=.c) -o $@
include port/pcfx/special.mk
