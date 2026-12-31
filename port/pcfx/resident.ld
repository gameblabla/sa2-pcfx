/* Resolve pointers in the complete link, then ship these sections on CD.
   Padding belongs to the allocation because CD reads write whole sectors. */
SECTIONS {
  /* The decomp's variables. Left alone they would follow the low RAM tables.
     First those that two linked consoles share: the hardware, the save, sound,
     large tables that every tick rebuilds and whatever PCFX_SHARED marks. */
  .bss_game ALIGN(256) (NOLOAD) : {
    *(EXCLUDE_FILE(*core.o) .bss.*)
    *core.o(.bss.shared*)
    *core.o(.bss._mus_* .bss._se_* .bss._voice_* .bss._dummy_song_header .bss._unused*)
    *core.o(.bss._gMPlay* .bss._gSoundInfo .bss._gCgbChans .bss._pcfxBgm .bss._pcfxJingle)
    *core.o(.bss._gFlash* .bss._gFlashMaxTime .bss._EraseFlash* .bss._ProgramFlash* .bss._PollFlash* .bss._WaitForFlash*)
    *core.o(.bss._gLoadedSaveGame .bss._gLastWrittenSaveGame .bss._gSaveSectorDataBuffer)
    *core.o(.bss._REG_BASE .bss._PLTT .bss._VRAM .bss._OAM .bss._DMAList .bss._gIntr*)
    *core.o(.bss._gBgPalette .bss._gObjPalette .bss._gOamBuffer .bss._gOamMallocBuffer .bss._gOamMallocCopiedOrder)
    *core.o(.bss._gBgOffsetsBuffer .bss._gVramGraphicsCopyQueue .bss._gVramGraphicsCopyQueueBuffer)
    *core.o(.bss._gTilemaps .bss._gCollisionTable .bss._gMultiSioArea .bss._gMultiBoot* .bss._gEwramHeap)
    *core.o(.bss._gFrameCount .bss._reset_requested .bss._gMultiplayerNames .bss._ewram_end .bss._iwram_end)
  }
  /* The rest exists once per console. See include/platform/pcfx/console.h. */
  .bss_console ALIGN(16) (NOLOAD) : {
    _console_start = .;
    *core.o(.bss.*)
    . = ALIGN(16);
    _console_end = .;
  }
  .graphics ALIGN(2048) : {
    _graphics_start = .;
    *(.act_graphics)
    . = ALIGN(2048);
    _graphics_end = .;
  }
  ASSERT(__zdaend <= __zdalimit, "low RAM is full")
  ASSERT(SIZEOF(.bss_console) <= 0x1000, "console state exceeds SECOND->state in link.c")
  ASSERT(SIZEOF(.graphics) > 0, "missing act data")
  ASSERT(_graphics_end <= 0x1a8000, "graphics overlap act")
  .level 0x1a8000 (NOLOAD) : { _level_start = .; . += 0x54000; }
} INSERT AFTER .bss;
/* Reads through a null pointer keep finding zeros. */
SECTIONS {
  .znull (NOLOAD) : { . += 0x400; }
} INSERT BEFORE .zbss;
