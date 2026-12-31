#include <assert.h>
#include <string.h>
typedef unsigned short u16;
enum { VDC1 = 1 };
static unsigned address, writes;
static u16 vram[65536];
static void vdc_set_vram_write(int chip, unsigned addr) { assert(chip == VDC1); address = addr; }
static void vdc_vram_stream(int chip) { assert(chip == VDC1); }
static void vdc_vram_put(int chip, u16 value)
{
    assert(chip == VDC1 && address < 0xff00);
    vram[address++] = value;
    writes++;
}
#include "patterns.h"

int main(void)
{
    vram_cache_reset();
    fixed_count = FIXED_OBJECTS;
    for (unsigned i = 0; i < OBJECT_LIMIT - FIXED_OBJECTS; i++)
        for (int j = 0; j < 64; j++)
            overflow_tiles[i][j] = (u16)(i * 64 + j);

    /* Pinned patterns never upload and always return themselves. */
    assert(visible_pattern(0) == OBJECT_BASE && !writes);
    assert(visible_pattern(FIXED_OBJECTS - 1) == OBJECT_BASE + FIXED_OBJECTS - 1 && !writes);

    /* Per-frame deduplication: 20 uses of the same overflow key = 1 upload, 1 slot. */
    vram_cache_begin_frame();
    unsigned first_slot = visible_pattern(FIXED_OBJECTS + 7);
    assert(first_slot >= OBJECT_BASE + FIXED_OBJECTS && first_slot < VDC1_SHARED_BASE);
    assert(writes == 64 && cache_misses == 1 && cache_hits == 0);
    for (int i = 0; i < 20; i++)
        assert(visible_pattern(FIXED_OBJECTS + 7) == first_slot);
    assert(writes == 64 && cache_misses == 1 && cache_hits == 20);

    /* Fill remaining slots completely with unique overflow patterns. */
    for (unsigned i = 1; i < CACHE_SLOTS; i++) {
        unsigned key = FIXED_OBJECTS + 10 + i;
        unsigned slot = visible_pattern(key);
        assert(slot >= OBJECT_BASE + FIXED_OBJECTS && slot < VDC1_SHARED_BASE);
        assert(!memcmp(vram + slot * 64, overflow_tiles[key - FIXED_OBJECTS], 128));
    }
    assert(cache_misses == CACHE_SLOTS && cache_evictions == 0);

    assert(visible_pattern(OBJECT_LIMIT - 1) == NO_PATTERN);
    assert(cache_evictions == 0);

    /* Next frame: touching all resident slots causes zero uploads. */
    vram_cache_begin_frame();
    unsigned prev_writes = writes;
    assert(visible_pattern(FIXED_OBJECTS + 7) == first_slot);
    for (unsigned i = 1; i < CACHE_SLOTS; i++)
        visible_pattern(FIXED_OBJECTS + 10 + i);
    assert(writes == prev_writes);

    /* Next frame: leave key+7 untouched for 2 frames so it becomes LRU victim. */
    vram_cache_begin_frame();
    for (unsigned i = 1; i < CACHE_SLOTS; i++)
        visible_pattern(FIXED_OBJECTS + 10 + i);
    vram_cache_begin_frame();
    for (unsigned i = 1; i < CACHE_SLOTS; i++)
        visible_pattern(FIXED_OBJECTS + 10 + i);
    unsigned evicted_slot = visible_pattern(OBJECT_LIMIT - 1);
    assert(evicted_slot == first_slot);
    assert(cache_evictions == 1);
    assert(!memcmp(vram + evicted_slot * 64, overflow_tiles[OBJECT_LIMIT - 1 - FIXED_OBJECTS], 128));

    /* Wraparound safety across 16-bit cache_gen rollover. */
    cache_gen = 0xffff;
    vram_cache_begin_frame();
    assert(cache_gen >= 2);
    unsigned after_wrap = visible_pattern(OBJECT_LIMIT - 2);
    assert(after_wrap >= OBJECT_BASE + FIXED_OBJECTS && after_wrap < VDC1_SHARED_BASE);
    return 0;
}
