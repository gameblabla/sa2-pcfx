# Keep the original camera projection and HUD coordinates in the framed viewport.
$(C_BUILDDIR)/game/sa2/special_stage/%.o: FXFLAGS += -DPCFX_SPECIAL_VIEW

# The C preprocessor handles C_DECL before LLVM assembles the V810 pointers.
$(OBJ_DIR)/special_levels.o: data/sa2/special_stage_levels.s port/pcfx/special.mk
	@mkdir -p $(@D)
	sed '/^\.include/d' $< > $(@:.o=.S)
	$(FXCC) '-DC_DECL(name)=_##name' '-DmSectionRodata=.section .rodata.special_levels,"a"' \
	    '-DmAlignWord=.balign 4' -DmPtr=.long -c $(@:.o=.S) -o $@

$(OBJ_DIR)/syscalls.o: libagbsyscall/libagbsyscall.c port/pcfx/special.mk
	@mkdir -p $(@D)
	$(FXCC) $(FXFLAGS) -Os -ffunction-sections -fdata-sections -DL_CpuSet=1 -DL_CpuFastSet=1 \
	    -DL_ArcTan2=1 -DL_Sqrt=1 -c $< -o $@

$(OBJ_DIR)/core.o: $(OBJ_DIR)/special_levels.o $(OBJ_DIR)/syscalls.o

$(OBJ_DIR)/audio_ids.inc: sound/sa2/song_table.inc port/pcfx/tools/audio_ids.py
	@mkdir -p $(@D)
	python3 port/pcfx/tools/audio_ids.py $< > $@.tmp && mv $@.tmp $@

$(C_BUILDDIR)/lib/m4a/m4a.o: FXFLAGS += -iquote $(OBJ_DIR)
$(C_BUILDDIR)/lib/m4a/m4a.o: $(OBJ_DIR)/audio_ids.inc
