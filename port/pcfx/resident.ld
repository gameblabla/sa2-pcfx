/* Resolve pointers in the complete link, then ship these sections on CD.
   Padding belongs to the allocation because CD reads write whole sectors. */
SECTIONS {
  .graphics ALIGN(2048) : {
    _graphics_start = .;
    *(.act_graphics)
    . = ALIGN(2048);
    _graphics_end = .;
  }
  ASSERT(SIZEOF(.graphics) > 0, "missing act data")
  ASSERT(_graphics_end <= 0x1a0000, "graphics overlap act")
  .level 0x1a0000 (NOLOAD) : { _level_start = .; . += 0x58000; }
} INSERT AFTER .bss;
