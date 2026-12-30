#pragma once

// Leave two complete SATB generations at the end of pattern memory.
// Every visible sprite can require a distinct 128-byte pattern.
enum { VDC_PATTERNS = 1020, OBJECT_LIMIT = 1440, FIXED_OBJECTS = VDC_PATTERNS - 2*64 };
static u16 overflow_tiles[OBJECT_LIMIT - FIXED_OBJECTS][64];
static u16 slot_keys[2][64];
static unsigned slot_page, fixed_count;

static unsigned visible_pattern(unsigned pattern, unsigned sprite_index)
{
    if (pattern < fixed_count) return pattern;
    unsigned slot = FIXED_OBJECTS + slot_page*64 + sprite_index;
    if (slot_keys[slot_page][sprite_index] != pattern) {
        const u16 *src = overflow_tiles[pattern-FIXED_OBJECTS];
        vdc_set_vram_write(VDC1,slot*64);
        vdc_vram_stream(VDC1);
        for (int i=0; i<64; i++) vdc_vram_put(VDC1,src[i]);
        slot_keys[slot_page][sprite_index] = pattern;
        vdc_set_vram_write(VDC1,0xff00+sprite_index*4);
        vdc_vram_stream(VDC1);
    }
    return slot;
}
