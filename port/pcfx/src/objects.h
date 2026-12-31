#pragma once
#include "../build/actors.h"
#include "../build/scenes.h"

#ifndef BINARY_LBA_ACTORS_BIN
#define BINARY_LBA_ACTORS_BIN 0
#endif

typedef struct {
    unsigned key;
    u16 first;
    u8 count, palette, width, height;
    u16 mirror;
} ObjectFrame;

typedef struct {
    u16 pattern;
    u8 x, y;
} ObjectPiece;

static const u8 *const object_header = screen_bank + 8192;
static const ObjectFrame *object_frames;
static const ObjectPiece *object_pieces;
static const u16 *object_colors;
static unsigned frame_count;
// Reserve BOOST_PALETTE (boost afterimages / boss hit-flash) and
// PLAYER_FX_PALETTE (Sonic Insta-Shield and character attack FX).
enum { FIXED_PALETTES = (sizeof actor_colors / (16 * sizeof(u16))) + 2 };
enum { DYN_PALETTES = 16 - FIXED_PALETTES };
static u8 active_palettes[DYN_PALETTES];
static u16 pal_gen[DYN_PALETTES];
static int resident_actors_sector = -1;
static int boss_flash_pal_loaded = -1;
static unsigned overflow_end = KRAM_VDC1_OVERFLOW_ADDR; // Free KRAM starts here

#include "patterns.h"

static inline void decode_object_shape(unsigned raw, int *w, int *h, unsigned *shape_attr)
{
    switch (raw & 0x7000u) {
    case 0x1000u: *w = 32; *h = 32; *shape_attr = 0x1100u; return;
    case 0x2000u: *w = 32; *h = 16; *shape_attr = 0x0100u; return;
    case 0x5000u: *w = 32; *h = 64; *shape_attr = 0x3100u; return;
    default:      *w = 16; *h = 16; *shape_attr = 0x0000u; return;
    }
}

// Unpack a sprite bank: directory to RAM, patterns to VDC1 and spare KRAM.
static COLD int install_objects(const u8 *bank, unsigned bytes, int resident)
{
    overflow_ram = 0;
    arena_forget();
    unsigned frames = read32(bank), pieces = read32(bank+4);
    unsigned palettes = read32(bank+8), patterns = read32(bank+12);
    if (frames > 2048 || pieces > 8192 || palettes > 32 || patterns > (resident ? 2048u : OBJECT_LIMIT)) return 0;
    unsigned desc = 16 + frames*sizeof(ObjectFrame) + pieces*sizeof(ObjectPiece) + palettes*32;
    if (desc > sizeof screen_bank - 8192 || desc + patterns*128 > bytes) return 0;
    u8 *dir = screen_bank+8192;
    memcpy(dir, bank, desc);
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
        unsigned shape = raw & 0x7000u;
        if (id >= patterns || (raw & ~0x7fffu) || (shape && shape != 0x1000u && shape != 0x2000u && shape != 0x5000u)) return 0;
        if (shape) {
            unsigned ncells = (shape == 0x5000u) ? 8u : (shape == 0x1000u ? 4u : 2u);
            if ((id & (ncells - 1u)) || id + ncells > patterns || id + ncells > FIXED_OBJECTS) return 0;
        }
    }
    memset(active_palettes, 255, sizeof active_palettes);
    memset(pal_gen, 0, sizeof pal_gen);
    vram_cache_reset();
    vdc_set_vram_write(VDC1, 0);
    vdc_vram_stream(VDC1);
    _Static_assert(HUD_FONT * 16 + sizeof hud_font / 2 <= VDC1_OBJECT_BASE * 64, "HUD font overlaps the objects");
    memset(hud_shown, 0, sizeof hud_shown);
    for (unsigned i = 0; i < HUD_FONT * 16; i++) vdc_vram_put(VDC1, HUD_FONT);
    for (unsigned i = 0; i < sizeof hud_font / 2; i++) vdc_vram_put(VDC1, hud_font[i]);
    vdc_set_vram_write(VDC1, VDC1_OBJECT_BASE * 64);
    vdc_vram_stream(VDC1);
    const u16 *tiles = (const u16 *)(bank+desc);
    fixed_count = patterns <= VDC_PATTERNS ? patterns : FIXED_OBJECTS;
    overflow_end = KRAM_VDC1_OVERFLOW_ADDR + (resident ? 0 : ((patterns - fixed_count) * 64 + 255) & ~255u);
    if (resident) {
        overflow_ram = tiles + FIXED_OBJECTS * 64;
    } else if (patterns > fixed_count) {
        upload(KRAM_VDC1_OVERFLOW_ADDR, tiles + fixed_count * 64, (patterns - fixed_count) * 128);
    }
    for (unsigned i=0; i<fixed_count*64; i++) vdc_vram_put(VDC1,tiles[i]);
    _Static_assert(sizeof actor_tiles <= VDC1_SHARED_PATTERNS * 128, "shared pattern overflow");
    vdc_set_vram_write(VDC1, VDC1_SHARED_BASE * 64);
    vdc_vram_stream(VDC1);
    for (unsigned i = 0; i < sizeof actor_tiles / 2; i++) vdc_vram_put(VDC1, actor_tiles[i]);
    boss_flash_pal_loaded = -1;
    return 1;
}

// Borrow the act window only before switching levels. The first 8 KiB of
// the screen buffer holds the cloud map, followed by 16 KiB for objects and 24 KiB for player poses.
static COLD int load_objects(unsigned index)
{
    if (index >= PLAYABLE_ACTS) return 0;
    // Act 1 and Act 2 share the exact same sector in actors.bin: skip CD read and
    // VDC1/KRAM re-upload completely when transitioning between them.
    if (resident_actors_sector == (int)actors[index].sector) {
        boss_flash_pal_loaded = -1;
        // The last act can end in a fade, which leaves its colors dimmed.
        memset(active_palettes, 255, sizeof active_palettes);
        return 1;
    }
    resident_actors_sector = -1;
    unsigned bytes = actors[index].bytes;
    if (bytes < 2048 || bytes > 0x54000 || (bytes & 2047)) return 0;
    if (!load_bank(BINARY_LBA_ACTORS_BIN + actors[index].sector, level_start, level_start + bytes)) return 0;
    if (!install_objects(level_start, bytes, 0)) return 0;
    resident_actors_sector = (int)actors[index].sector;
    return 1;
}

static const ObjectFrame *object_frame(unsigned key)
{
    // The same few frames come back every tick.
    static LOW_RAM u16 recent[128];
    u16 *memo = recent + ((key ^ (key >> 7)) & 127);
    if (*memo < frame_count && object_frames[*memo].key == key) return object_frames + *memo;
    unsigned lo = 0, hi = frame_count;
    while (lo < hi) {
        unsigned mid = (lo+hi)/2;
        if (object_frames[mid].key < key) lo = mid+1;
        else hi = mid;
    }
    if (lo >= frame_count || object_frames[lo].key != key) return NULL;
    *memo = (u16)lo;
    return object_frames + lo;
}

static void palette_blank(void)
{
    unsigned queue = palette_queue;
    palette_queue = 0;
    for (unsigned p = 0; queue; p++, queue >>= 1) {
        if (!(queue & 1)) continue;
        for (unsigned i = 256 + p*16; i < 272 + p*16; i++)
            tetsu_set_palette(i, stage_faded(sprite_pal[i - 256]));
    }
}

static void write_sprite_palette(unsigned p, const u16 *palette)
{
    if (!raster_running) {
        for (unsigned j = 0; j < 16; j++) set_sprite_color(p * 16 + j, palette[j]);
        return;
    }
    irq_disable();
    for (unsigned j = 0; j < 16; j++) sprite_pal[p * 16 + j] = palette[j];
    palette_queue |= 1u << p;
    irq_enable();
}

// LRU palette slot lookup: avoids re-uploading and reshuffling Tetsu palettes
// when objects enter or leave the screen.
enum { PAUSE_QUIT_PALETTE = 254 }; // Beside the bank's own, of which there are 32 at most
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
    write_sprite_palette(FIXED_PALETTES + victim,
                         pal == PAUSE_QUIT_PALETTE ? pause_quit_palette : object_colors + pal * 16);
    active_palettes[victim] = (u8)pal;
    pal_gen[victim] = cache_gen;
    return (int)(FIXED_PALETTES + victim);
}

static int special_active, scene_active;

static int active_boss_index(int level)
{
    unsigned zone = (unsigned)level / 4u;
    unsigned act = (unsigned)level % 4u;
    if (act == 2u && zone < 7u) return (int)zone;
    if (level == 28) return 0; // XX final boss rush starts with Boss 1
    if (level == 29) return 8; // True Area 53
    return -1;
}

// What the engine displayed, except the player and the HUD.
static void draw_object_list(const StageView *view)
{
#ifdef PCFX_TEST_STATS
    sprite_peak[0] = sprite_count[0]; sprite_peak[1] = sprite_count[1];
#endif
    int boss_idx = scene_active ? -1 : active_boss_index(view->level);
    unsigned flash_mask = (boss_idx >= 0 || scene_active) ? view->boss_flash_mask : 0u;
    if (boss_idx >= 0 && flash_mask && boss_flash_pal_loaded != boss_idx) {
        boss_flash_pal_loaded = boss_idx;
        write_sprite_palette(BOOST_PALETTE, boss_hit_palettes[boss_idx]);
    }

    // The GBA sorts by priority, then by display order. VDC1 always wins, but
    // what spills to VDC0 has to pass the player when it belongs in front.
    unsigned player = 0;
    while (player < oam_count && (oam_list[player].entry[4] & 1023)) player++;
    unsigned player_prio = player < oam_count ? terrain_priority(oam_list[player].entry) : 0;

    // Phase 1: resolve all visible sprites, palettes, and pattern uploads.
    for (unsigned i=0; i<oam_count; i++) {
        const u16 *entry = oam_list[i].entry;
        int x = (short)entry[0] + object_left, y = (short)entry[1] + object_top;
        unsigned key = oam_list[i].key;
        int jump = scene_active && key >= JUMP_FIRST && key <= JUMP_LAST && !((key - JUMP_FIRST) & 63);
        if (jump) {
            unsigned turn = view->matrices[(entry[2] >> 8) & 31] & 255;
            unsigned n = 0;
            while (n + 1 < sizeof scene_jump_turns && turn * 2 > scene_jump_turns[n] + scene_jump_turns[n+1])
                n++;
            key = SCENE_POSE_KEY + n;
        }
        int projected = special_active && (entry[2] & 1);
        if (projected) {
            unsigned matrix = (entry[2] >> 8) & 31;
            // Each affine parameter is the last word of a 12-byte entry.
            unsigned inverse = ((const u16 *)view->oam)[matrix*24 + 5];
            if (matrix == 30) {
                key += (view->matrices[30] & 15) << 20;
            } else {
                const u16 *bounds = matrix == 31 ? robot_bounds : ring_bounds;
                unsigned last = matrix == 31 ? sizeof robot_bounds / 2 : sizeof ring_bounds / 2;
                unsigned pose = 0;
                while (pose < last && inverse > bounds[pose]) pose++;
                // Pose 0 is the full size, which unscaled sprites use too.
                if (pose <= POSE_FULL_SIZE) pose = pose == POSE_FULL_SIZE ? 0 : pose + 1;
                key += pose << 20;
            }
        }
        const ObjectFrame *f = object_frame(key);
        if (projected && f) {
            unsigned matrix = (entry[2] >> 8) & 31;
            // DisplaySprite has already left out the border of the GBA's doubled
            // box for the robot and its arrow. The rings' own writer has not.
            int center = matrix == 31 ? 32 : matrix == 30 ? 8 : 16;
            x += center - f->width / 2;
            y += center - f->height / 2;
        }
        if (jump && f) {
            x += 32 - f->width / 2;
            y += 32 - f->height / 2;
        }
        if (!f || x+f->width<=0 || y+f->height<=view_first || y>=view_end) continue;
        unsigned oam_pal = entry[4] >> 12;
        int hw_pal;
        if (flash_mask && ((flash_mask >> oam_pal) & 1u)) {
            hw_pal = BOOST_PALETTE;
        } else {
            hw_pal = bind_object_palette(view->pause_quit && key >= PAUSE_FIRST && key <= PAUSE_LAST
                                         ? PAUSE_QUIT_PALETTE : f->palette);
            if (hw_pal < 0) { DROP(DROP_PALETTE); continue; }
        }
        unsigned flip = (entry[2]>>11)&3;
        if (jump || projected) flip = f->mirror;
        else if (entry[2]&1) {
            // Mirrors and half turns need no extra art. Other angles do.
            unsigned pose = view->matrices[(entry[2]>>8)&31];
            flip = pose >> 8;
            if (((pose + 64) & 255) >= 128) flip ^= 3;
        }
        unsigned prio = terrain_priority(entry);
        int in_front = player < oam_count && (prio < player_prio || (prio == player_prio && i < player));
        for (int j=0; j<f->count; j++) {
            const ObjectPiece *p = object_pieces+f->first+j;
            int pw, ph;
            unsigned shape_attr;
            decode_object_shape(p->pattern, &pw, &ph, &shape_attr);
            int sx = x + (flip&1 ? f->width-pw-p->x : p->x);
            int sy = y + (flip&2 ? f->height-ph-p->y : p->y);
            if (sx<=-pw || sy<=-ph || sx>=WIDTH || sy>=HEIGHT) continue;
            unsigned pattern = visible_pattern(p->pattern & 0x7ff);
            if (pattern == NO_PATTERN) { DROP(DROP_PATTERN); continue; }
            unsigned attr = (unsigned)hw_pal | prio | shape_attr
                | (((flip & 1) << 11) ^ (p->pattern & 0x800)) | ((flip & 2) << 14);
            place_object(sx, sy, pattern, attr, in_front);
        }
    }
    draw_rings_oam();
}

static void draw_objects(const StageView *view, int camera, int cx, int cy)
{
    vram_cache_begin_frame();
    if (camera) oam_count = 0;
    draw_object_list(view);
    if (scene_active) {
        // No terrain to hide behind. Drop the priority notes. The special
        // stages' sky is a VDC background, behind the sprites.
        unsigned front = special_active ? 0x80 : 0;
        for (int chip = 0; chip < 2; chip++)
            for (unsigned i = 0; i < sprite_count[chip]; i++) sprite_sat[chip][i][3] = (u16)((sprite_sat[chip][i][3] & ~0x30u) | front);
    } else {
        clip_sat(VDC0, 0, 0, 0, cx, cy);
        clip_sat(VDC1, 0, VDC_MAX_PATTERNS - 32 + (fields & 1)*16, 16, cx, cy);
    }
    raster_avoid_blank();
    if (!scene_active) hud_commit();
    sprite_commit_sat(VDC0);
    sprite_commit_sat(VDC1);
}
