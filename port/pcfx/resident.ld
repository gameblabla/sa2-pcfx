/* Resolve pointers in the complete link, then ship these sections on CD.
   Padding belongs to the allocation because CD reads write whole sectors. */
SECTIONS {
  .level ALIGN(2048) : {
    _level_start = .;
    *(.rodata.*_zone_1_act_1_fg*)
    . = ALIGN(2048);
    _level_end = .;
  }
  .graphics : {
    _graphics_start = .;
    *(.act_graphics)
    . = ALIGN(2048);
    _graphics_end = .;
  }
  ASSERT(SIZEOF(.level) > 0 && SIZEOF(.graphics) > 0, "missing act data")
  ASSERT(_graphics_end <= 0x1f8000, "act overlaps stack")
} INSERT AFTER .bss;
