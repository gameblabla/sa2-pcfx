#pragma once
#include "../build/actors.h"

#ifndef BINARY_LBA_ACTORS_BIN
#define BINARY_LBA_ACTORS_BIN 0
#endif

typedef struct {
    unsigned key;
    u16 first;
    u8 count, palette, width, height;
    u16 reserved;
} ObjectFrame;

typedef struct {
    u16 pattern;
    u8 x, y;
} ObjectPiece;

static const ObjectFrame *object_frames;
static const ObjectPiece *object_pieces;
static const u16 *object_colors;
static unsigned frame_count;
enum { FIXED_PALETTES = sizeof actor_colors / (16 * sizeof(u16)) };
enum { DYN_PALETTES = 16 - FIXED_PALETTES };
static u8 active_palettes[DYN_PALETTES];
static u16 pal_gen[DYN_PALETTES];

#include "patterns.h"

// Borrow the act window only before switching levels. The first 8 KiB of
// the screen buffer holds the cloud map, followed by 16 KiB for objects and 24 KiB for player poses.
static int load_objects(unsigned index)
{
    if (index >= PLAYABLE_ACTS) return 0;
    unsigned bytes = actors[index].bytes;
    if (bytes < 2048 || bytes > 0x54000 || (bytes & 2047)) return 0;
    if (!load_bank(BINARY_LBA_ACTORS_BIN + actors[index].sector, level_start, level_start + bytes)) return 0;
    unsigned frames = read32(level_start), pieces = read32(level_start+4);
    unsigned palettes = read32(level_start+8), patterns = read32(level_start+12);
    if (frames > 2048 || pieces > 8192 || palettes > 32 || patterns > OBJECT_LIMIT) return 0;
    unsigned desc = 16 + frames*sizeof(ObjectFrame) + pieces*sizeof(ObjectPiece) + palettes*32;
    if (desc > 16384 || desc + patterns*128 > bytes) return 0;
    u8 *dir = screen_bank+8192;
    memcpy(dir, level_start, desc);
    frame_count = frames;
    object_frames = (const ObjectFrame *)(dir+16);
    object_pieces = (const ObjectPiece *)(object_frames+frames);
    object_colors = (const u16 *)(object_pieces+pieces);
    for (unsigned i=0; i<frames; i++) {
        const ObjectFrame *f = object_frames+i;
        if (f->first+f->count > pieces || f->palette >= palettes) return 0;
        if (i && f->key <= object_frames[i-1].key) return 0;
    }
    for (unsigned i=0; i<pieces; i++) {
        unsigned raw = object_pieces[i].pattern, id = raw & 0x7ff;
        if (id >= patterns || (raw & ~0x1fffu)) return 0;
        if ((raw & 0x1000) && ((id & 3) || id+4 > patterns || id+4 > FIXED_OBJECTS)) return 0;
    }
    memset(active_palettes, 255, sizeof active_palettes);
    memset(pal_gen, 0, sizeof pal_gen);
    vram_cache_reset();
    vdc_set_vram_write(VDC1, 0);
    vdc_vram_stream(VDC1);
    const u16 *tiles = (const u16 *)(level_start+desc);
    fixed_count = patterns <= VDC_PATTERNS ? patterns : FIXED_OBJECTS;
    if (patterns > fixed_count) {
        king_set_kram_write(KRAM_VDC1_OVERFLOW_ADDR, 1);
        const u16 *ov = tiles + fixed_count * 64;
        unsigned words = (patterns - fixed_count) * 64;
        for (unsigned i = 0; i < words; i++) king_kram_write(ov[i]);
    }
    for (unsigned i=0; i<fixed_count*64; i++) vdc_vram_put(VDC1,tiles[i]);
    _Static_assert(sizeof actor_tiles <= VDC1_SHARED_PATTERNS * 128, "shared pattern overflow");
    vdc_set_vram_write(VDC1, VDC1_OBJECT_PATTERNS * 64);
    vdc_vram_stream(VDC1);
    for (unsigned i = 0; i < sizeof actor_tiles / 2; i++) vdc_vram_put(VDC1, actor_tiles[i]);
    return 1;
}

static const ObjectFrame *object_frame(unsigned key)
{
    unsigned lo = 0, hi = frame_count;
    while (lo < hi) {
        unsigned mid = (lo+hi)/2;
        if (object_frames[mid].key < key) lo = mid+1;
        else hi = mid;
    }
    return lo < frame_count && object_frames[lo].key == key ? object_frames+lo : NULL;
}

// LRU palette slot lookup: avoids re-uploading and reshuffling Tetsu palettes
// when objects enter or leave the screen.
static int bind_object_palette(unsigned pal)
{
    for (unsigned i = 0; i < DYN_PALETTES; i++) {
        if (active_palettes[i] == pal) {
            pal_gen[i] = cache_gen;
            return (int)(FIXED_PALETTES + i);
        }
    }
    unsigned victim = 0, best_age = 0;
    int found_empty = 0;
    for (unsigned i = 0; i < DYN_PALETTES; i++) {
        if (active_palettes[i] == 255) {
            victim = i;
            found_empty = 1;
            break;
        }
        unsigned age = (unsigned)(u16)(cache_gen - pal_gen[i]);
        if (age > best_age) {
            best_age = age;
            victim = i;
        }
    }
    // Don't clobber a palette already bound on this frame.
    if (!found_empty && best_age == 0)
        return -1;
    for (int j = 0; j < 16; j++)
        tetsu_set_palette(256 + (FIXED_PALETTES + victim) * 16 + j, object_colors[pal * 16 + j]);
    active_palettes[victim] = (u8)pal;
    pal_gen[victim] = cache_gen;
    return (int)(FIXED_PALETTES + victim);
}

static void draw_objects(const StageView *view, int camera, int cx, int cy)
{
    const u16 *entry = view->oam;
    vram_cache_begin_frame();
    spill_base = VDC_MAX_PATTERNS - 2 * SPILL_SIZE + (fields & 1) * SPILL_SIZE;
    spill_used = 0;
    unsigned player_end = sizeof actor_tiles / 128 + active_layout[4] + 2 * active_layout[5]
        + (active_layout[12] ? 8 : 0);
    int can_spill = player_end <= VDC_MAX_PATTERNS - 2 * SPILL_SIZE;
    // Phase 1: resolve all visible sprites, palettes, and pattern uploads.
    for (int i=0; !camera && i<128; i++, entry+=6) {
        int x = (short)entry[0], y = (short)entry[1];
        if (x>=WIDTH || y>=HEIGHT || (entry[2]&3)==2) continue;
        unsigned key = view->keys[entry[4]&1023];
        const ObjectFrame *f = object_frame(key);
        if (!f || x+f->width<=0 || y+f->height<=0) continue;
        int hw_pal = bind_object_palette(f->palette);
        if (hw_pal < 0) continue;
        unsigned flip = entry[2]&1 ? 0 : (entry[2]>>11)&3;
        for (int j=0; j<f->count; j++) {
            const ObjectPiece *p = object_pieces+f->first+j;
            int side = (p->pattern & 0x1000) ? 32 : 16;
            int sx = x + (flip&1 ? f->width-side-p->x : p->x);
            int sy = y + (flip&2 ? f->height-side-p->y : p->y);
            if (sx<=-side || sy<=-side || sx>=WIDTH || sy>=HEIGHT) continue;
            unsigned pattern = visible_pattern(p->pattern & 0x7ff);
            if (pattern >= VDC_PATTERNS) continue;
            unsigned attr = hw_pal | terrain_priority(entry) | (side == 32 ? 0x1100 : 0)
                | (((flip & 1) << 11) ^ (p->pattern & 0x800)) | ((flip & 2) << 14);
            if (!sprite_queue(VDC1, sx, sy, pattern, attr) && can_spill)
                spill_object(sx, sy, pattern, attr);
        }
    }
    unsigned room = can_spill ? (VDC_MAX_PATTERNS - 2*SPILL_SIZE - player_end)/2 : 0;
    clip_sat(VDC0, player_end + (fields & 1)*room, room, cx, cy);
    clip_sat(VDC1, VDC_MAX_PATTERNS - 32 + (fields & 1)*16, 16, cx, cy);
    sprite_commit_sat(VDC0);
    sprite_commit_sat(VDC1);
}
