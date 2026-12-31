/* Resolve pointers in the complete link, then ship these sections on CD.
   Padding belongs to the allocation because CD reads write whole sectors. */
SECTIONS {
  /* The decomp's variables. Left alone they would follow the low RAM tables. */
  .bss_game ALIGN(256) (NOLOAD) : { *(.bss.*) }
  .graphics ALIGN(2048) : {
    _graphics_start = .;
    *(.act_graphics)
    . = ALIGN(2048);
    _graphics_end = .;
  }
  ASSERT(__zdaend <= __zdalimit, "low RAM is full")
  ASSERT(SIZEOF(.graphics) > 0, "missing act data")
  ASSERT(_graphics_end <= 0x1a8000, "graphics overlap act")
  .level 0x1a8000 (NOLOAD) : { _level_start = .; . += 0x54000; }
} INSERT AFTER .bss;
/* Reads through a null pointer keep finding zeros. */
SECTIONS {
  .znull (NOLOAD) : { . += 0x400; }
} INSERT BEFORE .zbss;
