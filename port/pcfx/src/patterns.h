#pragma once
#include "kram_map.h"

/*
 * Generation-tagged LRU + per-frame deduplicating pattern cache for VDC1.
 *
 * Unlike a 1:1 sprite-index mapping (which reserves 128 slots and uploads
 * duplicate copies when multiple sprites share a tile), this cache:
 *   - Keeps hot/common patterns pinned in slots [0, fixed_count).
 *   - Deduplicates identical overflow patterns within and across frames.
 *   - Protects slots used in the current or previous SATB generation from
 *     early eviction whenever an older or empty slot is available.
 */
enum {
    VDC_PATTERNS  = VDC1_OBJECT_PATTERNS,
    OBJECT_LIMIT  = VDC1_OBJECT_LIMIT,
    CACHE_SLOTS   = VDC1_CACHE_SLOTS,
    FIXED_OBJECTS = VDC1_FIXED_OBJECTS,
    OBJECT_BASE   = VDC1_OBJECT_BASE,
    NO_PATTERN    = 0xffff
};

#ifndef PCFX_DISC
static u16 overflow_tiles[OBJECT_LIMIT - FIXED_OBJECTS][64];
#endif
#ifdef PCFX_DISC
// Scene banks stay in the act window. Their overflow comes from RAM, since
// a rotated BG0 takes every KRAM slot and stalls reads during the picture.
static const u16 *overflow_ram;
#endif
static u16 slot_keys[CACHE_SLOTS];
static u16 slot_gen[CACHE_SLOTS];
// The slot of each streamed pattern, 0xff if none.
static unsigned char pattern_slot[2048 - FIXED_OBJECTS];
static unsigned short cache_gen;
static unsigned fixed_count;
static unsigned cache_hits, cache_misses, cache_evictions;

static inline void vram_cache_reset(void)
{
    memset(slot_keys, 0xff, sizeof slot_keys);
    memset(slot_gen, 0, sizeof slot_gen);
    memset(pattern_slot, 0xff, sizeof pattern_slot);
    cache_gen = 1;
    cache_hits = cache_misses = cache_evictions = 0;
}

static inline void vram_cache_begin_frame(void)
{
    cache_gen++;
    if (!cache_gen) {
        /* Keep relative ages bounded across 16-bit wraparound. */
        memset(slot_gen, 0, sizeof slot_gen);
        cache_gen = 2;
    }
}

/* Returns the place of a pattern in VDC1 ready for SATB use, or NO_PATTERN.
 * Callers should resolve patterns before starting the SATB stream so no
 * mid-SATB VRAM write-pointer switching is required. */
static unsigned visible_pattern(unsigned pattern)
{
    if (pattern < fixed_count)
        return OBJECT_BASE + pattern;

    unsigned resident = pattern_slot[pattern - FIXED_OBJECTS];
    if (resident < CACHE_SLOTS) {
        slot_gen[resident] = cache_gen;
        cache_hits++;
        return OBJECT_BASE + FIXED_OBJECTS + resident;
    }

    /* Cache miss: prefer empty slot, then oldest slot not in active/prev SATB. */
    unsigned victim = 0;
    unsigned best_score = 0;
    int found_empty = 0;
    for (unsigned i = 0; i < CACHE_SLOTS; i++) {
        if (slot_keys[i] == 0xffffu) {
            victim = i;
            found_empty = 1;
            break;
        }
        unsigned age = (unsigned)(u16)(cache_gen - slot_gen[i]);
        /* Both SATs may reference patterns from this frame. */
        if (age == 0)
            continue;
        /* Strongly prefer age >= 2 (retired from previous SATB) over age == 1. */
        unsigned score = (age >= 2) ? (age + 0x10000u) : age;
        if (score > best_score) {
            best_score = score;
            victim = i;
        }
    }

    if (!found_empty && !best_score) return NO_PATTERN;
    if (!found_empty) {
        cache_evictions++;
        pattern_slot[slot_keys[victim] - FIXED_OBJECTS] = 0xff;
    }
    cache_misses++;

    unsigned slot = OBJECT_BASE + FIXED_OBJECTS + victim;
#ifdef PCFX_DISC
    vdc_set_vram_write(VDC1, slot * 64u);
    if (overflow_ram) {
        const u16 *src = overflow_ram + (pattern - FIXED_OBJECTS) * 64u;
        vdc_vram_stream(VDC1);
        for (int i = 0; i < 64; i++)
            vdc_vram_put(VDC1, src[i]);
    } else {
        king_set_kram_read(KRAM_VDC1_OVERFLOW_ADDR + (pattern - FIXED_OBJECTS) * 64u, 1);
        king_kram_stream();
        vdc_vram_stream(VDC1);
        for (int i = 0; i < 64; i++)
            vdc_vram_put(VDC1, king_kram_get());
    }
#else
    const u16 *src = overflow_tiles[pattern - FIXED_OBJECTS];
    vdc_set_vram_write(VDC1, slot * 64u);
    vdc_vram_stream(VDC1);
    for (int i = 0; i < 64; i++)
        vdc_vram_put(VDC1, src[i]);
#endif
    slot_keys[victim] = (u16)pattern;
    pattern_slot[pattern - FIXED_OBJECTS] = (unsigned char)victim;
    slot_gen[victim] = cache_gen;
    return slot;
}
