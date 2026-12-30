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
FXCC := $(LLVM)/clang --target=v810-unknown-pcfx -isystem $(FX)/v810-sysroot/include
FXFLAGS := -iquote include -DEUROPE -DGAME=GAME_SA2 -DPORTABLE=1 -DPLATFORM_PCFX=1 -DPLATFORM_GBA=0 -DPLATFORM_SDL=0 -DPLATFORM_WIN32=0 -DCPU_ARCH_X86=0 -DCPU_ARCH_ARM=0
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
	@$(FXCC) -Os -ffunction-sections -fdata-sections -std=gnu99 -c $(@:.o=.c) -o $@
include port/pcfx/special.mk
