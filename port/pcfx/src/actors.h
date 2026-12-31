#pragma once
#include <pcfx/vdc.h>
#include "play.h"
#include "entities.h"
#include "kram_map.h"

// Next word of a VRAM read, after vdc_set_vram_read and vdc_vram_stream.
static inline u16 vdc_vram_get(int chip)
{
    unsigned v;
    __asm__ volatile ("in.h 4[%1], %0" : "=r"(v) : "r"(0x400u + ((unsigned)chip << 8)) : "memory");
    return (u16)v;
}
#include "sat.h"

enum {
    BOOST_PALETTE = sizeof actor_colors / (16 * sizeof(u16)),
    PLAYER_FX_PALETTE = BOOST_PALETTE + 1
};

// VDC0 holds the shared 16x16 patterns, then the player's. The HUD's 8x8 font
// follows its map on VDC1.
enum { VDC0_PLAYER = sizeof actor_tiles / 128, HUD_FONT = 64 };
// Kept clear above the HUD for CRTs. UI_TOP in stage_ui.c.
enum { HUD_TOP = 16 };

// Sprite colors before any fade. Stage fades blend from these.
static u16 sprite_pal[256];
static unsigned stage_fade; // Weight 0 to 16, bit 5 for white

static u16 blend_yuv(u16 a, u16 b, unsigned t)
{
    /* Blend YUV color a toward b with weight t in [0, 16]. */
    if (t == 0) return a;
    if (t >= 16) return b;
    unsigned it = 16u - t;
    unsigned y = (((a >> 8) & 255u) * it + ((b >> 8) & 255u) * t + 8u) >> 4;
    unsigned u = (((a >> 4) & 15u) * it + ((b >> 4) & 15u) * t + 8u) >> 4;
    unsigned v = ((a & 15u) * it + (b & 15u) * t + 8u) >> 4;
    return (u16)((y << 8) | (u << 4) | v);
}

static u16 stage_faded(u16 color)
{
    return blend_yuv(color, (stage_fade & 32) ? 0xfd88 : 0x0088, stage_fade & 31);
}

static void set_sprite_color(unsigned i, u16 color)
{
    sprite_pal[i] = color;
    tetsu_set_palette(256 + i, stage_faded(color));
}

static COLD void init_actors(void)
{
    vdc_init_5MHz(VDC0);
    vdc_init_5MHz(VDC1);
    tetsu_set_vdc_palette(256,256);
    for (unsigned i=0; i<sizeof actor_colors/2; i++) set_sprite_color(i,actor_colors[i]);
    vdc_set_vram_write(VDC0, 0);
    vdc_vram_stream(VDC0);
    for (unsigned i = 0; i < sizeof actor_tiles / 2; i++) vdc_vram_put(VDC0, actor_tiles[i]);
    // The HUD's digits start four pixels off the cells.
    vdc_setreg(VDC1, VDC_REG_MWR, 0);
    vdc_setreg(VDC1, VDC_REG_BXR, 4);
    vdc_setreg(VDC1, VDC_REG_BYR, (256 - HUD_TOP) & 255);
    vdc_setreg(VDC0,VDC_REG_CR,VDC_CR_SB);
    vdc_setreg(VDC0,VDC_REG_DCR,VDC_DCR_SATB_AUTO);
}

// VDC1 wins opaque overlaps. Submit the HUD first and let either chip
// absorb shared tiles when the preferred SAT or scanline is full.
static int shared_sprite(int front, int x, int y, unsigned pattern, unsigned attr)
{
    if (front && sprite_queue(VDC1, x, y, VDC1_SHARED_BASE + pattern, attr)) return 1;
    if (sprite_queue(VDC0, x, y, pattern, attr)) return 1;
    if (!front && sprite_queue(VDC1, x, y, VDC1_SHARED_BASE + pattern, attr)) return 1;
    DROP(DROP_SHARED);
    return 0;
}

// Bits 4-5 are software-only until the SAT is clipped.
static unsigned terrain_priority(const u16 *entry) { return (entry[4] >> 6) & 0x30; }

// Entries that can be on screen, in display order. Every pass below reads
// this list instead of all 128 slots. Most of those are empty.
static LOW_RAM struct { const u16 *entry; unsigned key; } oam_list[128];
static unsigned oam_count;

static void oam_scan(const StageView *view, int left, int top)
{
    const u16 *entry = view->oam;
    oam_count = 0;
    for (unsigned i = 0; i < 128; i++, entry += 6) {
        if ((short)entry[0] >= WIDTH - left || (short)entry[1] >= view_end - top || (entry[2] & 3) == 2) continue;
        oam_list[oam_count].entry = entry;
        oam_list[oam_count++].key = view->keys[entry[4] & 1023];
    }
}

// VDC1's background shows the time, rings and score, in front of its sprites
// and VDC0's. As sprites the 8 pixel digits took a whole fetch each, and a boss at the top of the screen lost
// parts to them. Only the cells that change are written, with the sprites.
// The split view's second pair of rows starts below its bar.
static u16 hud_cells[4*32], hud_shown[4*32];

static void hud_clear(void) { memset(hud_cells, 0, sizeof hud_cells); }

static int hud_digit(unsigned key, int x, int y, unsigned palette)
{
    unsigned glyph = key - (hud_font_key[0] | (unsigned)hud_font_key[1] << 16);
    y -= HUD_TOP;
    if (glyph > 20 || (glyph & 1) || (y && y != 14)) return 0;
    if (glyph == 20) x++;
    if ((x & 7) != 4 || (unsigned)x >= WIDTH - 8) return 0;
    u16 *cell = hud_cells + (y ? 64 : 0) + (x + 4) / 8;
    // Tile 0 of the font is empty. A glyph has two tiles for each height.
    unsigned tile = 1 + glyph * 2 + (y ? 2 : 0);
    cell[0] = (u16)(palette << 12 | tile);
    cell[32] = (u16)(palette << 12 | (tile + 1));
    return 1;
}

static void hud_commit(void)
{
    int open = 0;
    for (unsigned i = 0; i < 4*32; i++) {
        if (hud_cells[i] == hud_shown[i]) {
            open = 0;
            continue;
        }
        if (!open || i == 64) {
            vdc_set_vram_write(VDC1, PcfxLocal && i >= 64 ? i + 12*32 : i);
            vdc_vram_stream(VDC1);
            open = 1;
        }
        hud_shown[i] = hud_cells[i];
        vdc_vram_put(VDC1, hud_cells[i] + HUD_FONT);
    }
    vdc_layers[VDC1] = VDC_CR_SB | VDC_CR_BB;
}

// The engine publishes extended OAM in display order. Each HUD entry
// references a complete preconverted frame through its logical OBJ slot.
static int draw_hud(void)
{
    int n = 0;
    const unsigned short *last = hud_frames + sizeof hud_frames / sizeof *hud_frames - 6;
    unsigned lowest = hud_frames[0] | ((unsigned)hud_frames[1] << 16);
    unsigned highest = last[0] | ((unsigned)last[1] << 16);
    for (unsigned i = 0; i < oam_count; i++) {
        const unsigned short *entry = oam_list[i].entry;
        unsigned key = oam_list[i].key;
        if (key < lowest || key > highest) continue;
        int x = (short)entry[0], y = (short)entry[1];
        if (x <= -64 || y <= -32) continue;
        for (unsigned j = 0; j < sizeof hud_frames / sizeof *hud_frames; j += 6) {
            const unsigned short *f = hud_frames + j;
            unsigned candidate = f[0] | ((unsigned)f[1] << 16);
            if (candidate > key) break;
            if (candidate != key) continue;
            if (hud_digit(key, x, y, f[3])) break;
            for (int k = 0, column = 0, row = 0; k < f[5] && n < 48; k++) {
                n += shared_sprite(1, x + 16*column, y + 16*row, f[2]+k, f[3]);
                if (++column == f[4]) {
                    column = 0;
                    row++;
                }
            }
            break;
        }
    }
    return n;
}

// Scenes place the 240x160 picture inside the PC-FX one. A split view moves
// the part of it that it shows.
static int object_left, object_top;

static const u16 *player_frames, *player_pieces, *player_rot_dir;
enum { RACE_FIXED = 280 }; // Patterns of each racer that stay on VDC0
static unsigned pose_limit = ~0u; // Patterns of the player that are in memory
static unsigned cached_pose = 65535, pose_slot;
static unsigned cached_comp = 65535, comp_slot;
static int loaded_character = -1;
static const unsigned *active_layout; /* sector, total_sec, dir_sec, total_frames, fixed, slots, base, rot_cnt, rot_steps, key_base, comp_key_base, comp_first, comp_count */

static void select_player_layout(unsigned ch)
{
    if (ch >= 5) ch = 0;
    active_layout = player_table + ch * 13;
    pose_limit = ~0u;
    cached_pose = 65535;
    cached_comp = 65535;
}

// Alternate slots so the previous SATB can finish scanning its patterns.
static void prepare_pose(unsigned frame)
{
    if (frame == cached_pose) return;
    cached_pose = frame;
    pose_slot ^= 1;
    unsigned fixed = active_layout[4], slots = active_layout[5];
    unsigned first = player_frames[frame*2+1];
    for (unsigned i=first; i<player_frames[frame*2+3]; i+=2) {
        unsigned pattern = player_pieces[i] & 0x1fffu;
        if (pattern < fixed) continue;
        king_set_kram_read(KRAM_PAGE1_BASE + (pattern-fixed)*64, 1);
        king_kram_stream();
        unsigned slot = fixed + pose_slot*slots + (i-first)/2;
        vdc_set_vram_write(VDC0, (VDC0_PLAYER + slot)*64);
        vdc_vram_stream(VDC0);
        for (int j=0; j<64; j++) vdc_vram_put(VDC0, king_kram_get());
    }
}

static void prepare_comp_pose(unsigned frame)
{
    if (frame == cached_comp) return;
    cached_comp = frame;
    comp_slot ^= 1;
    unsigned fixed = active_layout[4], slots = active_layout[5];
    unsigned first = player_frames[frame*2+1];
    for (unsigned i=first; i<player_frames[frame*2+3]; i+=2) {
        unsigned pattern = player_pieces[i] & 0x1fffu;
        if (pattern < fixed) continue;
        king_set_kram_read(0x80000000u + (pattern-fixed)*64, 1);
        king_kram_stream();
        unsigned slot = fixed + 2*slots + comp_slot*4 + (i-first)/2;
        vdc_set_vram_write(VDC0, (VDC0_PLAYER + slot)*64);
        vdc_vram_stream(VDC0);
        for (int j=0; j<64; j++) vdc_vram_put(VDC0, king_kram_get());
    }
}

static unsigned resolve_rotated_frame(unsigned base_key, unsigned angle_idx, unsigned base_frame)
{
    unsigned rot_count = active_layout[7], rot_steps = active_layout[8];
    if (!rot_count || !rot_steps || angle_idx == 0 || angle_idx > rot_steps) return base_frame;
    unsigned stride = 1u + rot_steps;
    unsigned lo = 0, hi = rot_count;
    while (lo < hi) {
        unsigned mid = (lo + hi) / 2;
        unsigned k = player_rot_dir[mid * stride];
        if (k < base_key) lo = mid + 1;
        else hi = mid;
    }
    if (lo < rot_count && player_rot_dir[lo * stride] == base_key)
        return player_rot_dir[lo * stride + angle_idx];
    return base_frame;
}

static int pose_resident(unsigned frame)
{
    if (pose_limit == ~0u) return 1;
    for (unsigned i = player_frames[2*frame+1]; i < player_frames[2*frame+3]; i += 2)
        if ((player_pieces[i] & 0x1fffu) >= pose_limit) return 0;
    return 1;
}

// Exact N-angle x 4-flip symmetry matching GBA TransformSprite.
// N = 2 * (rot_steps + 1): 16 angles (rot_steps=7) or 8 angles (rot_steps=3).
// Returns the offline frame nearest to the rotation and adjusts the mirror bits.
// *drawn is the rotation that this frame shows.
static unsigned pose_frame(unsigned frame, unsigned rotation, unsigned *fx, unsigned *fy, unsigned *drawn)
{
    *drawn = 0;
    unsigned half = active_layout[8] + 1u;
    if (half == 1u) return frame;
    unsigned turn = 0;
    // Two racers may not have the finest turns in memory. Take the nearest one
    // of the next coarser set then. The quarter turns are always there.
    for (unsigned step = 1; step < half; step *= 2) {
        unsigned angles = 2u * half / step;
        unsigned a = ((rotation * angles + 128u) >> 8) & (angles - 1u);
        *drawn = a * 256u / angles;
        if (*fx ^ *fy) a = (angles - a) & (angles - 1u);
        turn = a >= angles / 2;
        if (turn) a -= angles / 2;
        if (!a) break;
        unsigned rotated = resolve_rotated_frame(player_frames[2*frame], a * step, frame);
        if (rotated == frame) {
            *drawn = 0;
            return frame;
        }
        if (step * 2 >= half || pose_resident(rotated)) {
            frame = rotated;
            break;
        }
    }
    *fx ^= turn;
    *fy ^= turn;
    return frame;
}

// SA2 places a turned frame for its exact rotation. Move the center (x, y) to
// where the rotation that is drawn puts it, or the frame comes off its pivot.
static void pose_center(const StageView *view, unsigned matrix, unsigned drawn, int *x, int *y)
{
    extern const short gSineTable[1280];
    unsigned turn = (drawn - view->matrices[matrix]) & 255u;
    if (!turn) return;
    int s = gSineTable[turn * 4], c = gSineTable[turn * 4 + 256];
    int px = view->pivots[matrix].x, py = view->pivots[matrix].y, dx = *x - px, dy = *y - py;
    *x = px + ((dx * c - dy * s + 8192) >> 14);
    *y = py + ((dx * s + dy * c + 8192) >> 14);
}

static int find_player_frame(unsigned rel_key)
{
    unsigned base_count = active_layout[6];
    unsigned lo = 0, hi = base_count;
    while (lo < hi) {
        unsigned mid = (lo + hi) / 2;
        if (player_frames[2 * mid] < rel_key) lo = mid + 1;
        else hi = mid;
    }
    if (lo < base_count && player_frames[2 * lo] == rel_key)
        return (int)lo;
    return -1;
}

// Render secondary player-animation OAM entries: boost afterimages (PCFX_TRAIL_PALETTE,
// using the offline-baked boost palette), Sonic's double-jump blue Insta-Shield
// (anim 17), boost attack (anim 15), trick FX (anim 51), and Knuckles attack FX.
// Copies only overflow patterns (>= fixed) into the VDC0 arena.
static void draw_player_fx_oam(const StageView *view)
{
    unsigned key_base = active_layout[9];
    unsigned fixed = active_layout[4];
    unsigned base_count = active_layout[6];
    if (!base_count) return;
    unsigned max_rel = player_frames[2 * (base_count - 1)];
    unsigned copies = 0;

    for (unsigned i = 0; i < oam_count; i++) {
        const unsigned short *entry = oam_list[i].entry;
        unsigned raw_key = oam_list[i].key;
        if (raw_key < key_base || raw_key == 65535u) continue;
        // On GBA, gPlayerBodyPSI always occupies OBJ_VRAM0 (tileNum == 0) and is
        // already rendered above; skip it here so we never draw a double player.
        if ((entry[4] & 1023u) == 0u) continue;
        int x = (short)entry[0], y = (short)entry[1];
        if (x <= -64 || y <= -64) continue;
        unsigned rel = raw_key - key_base;
        if (rel > max_rel) continue;
        int frame_idx = find_player_frame(rel);
        if (frame_idx < 0) continue;

        unsigned frame = (unsigned)frame_idx;
        // Each afterimage carries the rotation Sonic had when it was recorded.
        const PcfxPlayerFrame *dims = NULL;
        for (int j = 0; j < PCFX_PLAYER_FRAMES && !dims; j++)
            if (view->player_frames[j].tile == (entry[4] & 1023u)) dims = &view->player_frames[j];
        if (!dims) continue;
        int ow = dims->w, oh = dims->h;
        unsigned hw_fx = (entry[2] >> 11) & 1u, hw_fy = (entry[2] >> 12) & 1u;
        int ax = x + ow / 2, ay = y + oh / 2;
        if (entry[2] & 1u) {
            unsigned matrix = (entry[2] >> 8) & 31u, pose = view->matrices[matrix], drawn;
            hw_fx = ((pose >> 8) ^ dims->flip) & 1u;
            hw_fy = ((pose >> 9) ^ (dims->flip >> 1)) & 1u;
            frame = pose_frame(frame, pose & 255u, &hw_fx, &hw_fy, &drawn);
            pose_center(view, matrix, drawn, &ax, &ay);
        }
        ay += oh - oh / 2;

        // 4/5 mark character attack FX
        // (Sonic Insta-Shield pal_002, Tails Super Tail Swipe pal_014, Knuckles pal_023, Amy pal_014).
        unsigned oam_pal = entry[4] >> 12;
        unsigned pal = (oam_pal == PCFX_TRAIL_PALETTE) ? BOOST_PALETTE
                     : (oam_pal == 4u || oam_pal == 5u) ? PLAYER_FX_PALETTE
                     : 0u;
        unsigned prio = terrain_priority(entry);

        unsigned first = player_frames[2 * frame + 1];
        unsigned end = player_frames[2 * frame + 3];
        for (unsigned j = first; j < end; j += 2) {
            unsigned xy = player_pieces[j + 1];
            int dx = (int)(xy & 255) - 128, dy = (int)(xy >> 8) - 128;
            if (hw_fx) dx = -dx - 16;
            if (hw_fy) dy = -dy - 16 - oh;
            unsigned raw = player_pieces[j];
            unsigned pattern = raw & 0x1fffu;
            unsigned pfx = (raw >> 13) & 1u;
            unsigned pfy = (raw >> 14) & 1u;
            unsigned vdc_pat;
            if (pattern < fixed) {
                vdc_pat = VDC0_PLAYER + pattern;
            } else {
                // Leave the objects some of the arena.
                int held, slot = copies < 32 ? arena_take(ARENA_PLAYER | pattern, 1, &held) : -1;
                if (slot < 0) continue;
                if (!held) {
                    copies++;
                    king_set_kram_read(0x80000000u + (pattern - fixed) * 64u, 1);
                    king_kram_stream();
                    vdc_set_vram_write(VDC0, (unsigned)slot * 64u);
                    vdc_vram_stream(VDC0);
                    for (int k = 0; k < 64; k++) vdc_vram_put(VDC0, king_kram_get());
                }
                vdc_pat = (unsigned)slot;
            }
            sprite_queue(VDC0, ax + dx, ay + dy, vdc_pat,
                         pal | prio | (((hw_fx ^ pfx) & 1u) << 11) | (((hw_fy ^ pfy) & 1u) << 15));
        }
    }
}

static int draw_companion_oam(int n)
{
    unsigned comp_count = active_layout[12];
    if (!comp_count) return n;
    unsigned comp_base = active_layout[10];
    unsigned comp_first = active_layout[11];
    unsigned fixed = active_layout[4], slots = active_layout[5];
    unsigned pal = cheese_palette[0];
    for (unsigned i = 0; i < oam_count && n < 64; i++) {
        const unsigned short *entry = oam_list[i].entry;
        unsigned key = oam_list[i].key;
        if (key < comp_base || key >= comp_base + 1600u) continue;
        int x = (short)entry[0], y = (short)entry[1];
        if (x <= -32 || y <= -32) continue;
        unsigned rel = key - comp_base;
        unsigned lo = 0, hi = comp_count;
        while (lo < hi) {
            unsigned mid = (lo + hi) / 2;
            unsigned k = player_frames[2 * (comp_first + mid)];
            if (k < rel) lo = mid + 1;
            else hi = mid;
        }
        if (lo >= comp_count || player_frames[2 * (comp_first + lo)] != rel) continue;
        unsigned frame = comp_first + lo;
        prepare_comp_pose(frame);
        unsigned flip = entry[2] & 1 ? 0 : (entry[2] >> 11) & 3;
        unsigned first = player_frames[2 * frame + 1];
        unsigned end = player_frames[2 * frame + 3];
        for (unsigned j = first; j < end && n < 64; j += 2) {
            unsigned xy = player_pieces[j + 1];
            int dx = (int)(xy & 255) - 128, dy = (int)(xy >> 8) - 128;
            if (flip & 1) dx = -dx - 16;
            if (flip & 2) dy = -dy - 16;
            unsigned raw = player_pieces[j];
            unsigned pattern = raw & 0x1fffu;
            unsigned pfx = (raw >> 13) & 1u;
            unsigned pfy = (raw >> 14) & 1u;
            if (pattern >= fixed)
                pattern = fixed + 2 * slots + comp_slot * 4 + (j - first) / 2;
            sprite_queue(VDC0, x + 12 + dx, y + 24 + dy, VDC0_PLAYER + pattern,
                   pal | terrain_priority(entry) | (((flip & 1) ^ pfx) << 11) | ((((flip >> 1) & 1) ^ pfy) << 15));
            n++;
        }
    }
    return n;
}

// They come after the other objects. A dozen rings leave a hurt player at
// one spot, and would push a boss off those lines.
static int rings_due;

static void draw_rings_oam(void)
{
    if (!rings_due) return;
    rings_due = 0;
    // SA2_ANIM_RING tile keys: 4 consecutive 16x16 (4-tile) frames.
    enum { RING_KEY_BASE = 121277, RING_KEY_LAST = 121289 };
    for (unsigned i = 0; i < oam_count; i++) {
        const unsigned short *entry = oam_list[i].entry;
        unsigned key = oam_list[i].key;
        if (key < RING_KEY_BASE || key > RING_KEY_LAST || ((key - RING_KEY_BASE) & 3)) continue;
        int x = (short)entry[0], y = (short)entry[1] + object_top;
        if (x <= -16 || y <= view_first - 16 || y >= view_end) continue;
        shared_sprite(0, x, y, (key - RING_KEY_BASE) >> 2, 1 | terrain_priority(entry));
    }
}

static void draw_body(const StageView *p)
{
    // SA2 reserves the first OBJ slots for the single-player body.
    unsigned raw_key = p->keys[0];
    unsigned key_base = active_layout[9];
    unsigned key = (raw_key >= key_base && raw_key != 65535) ? (raw_key - key_base) : 65535;
    unsigned fixed = active_layout[4], slots = active_layout[5];
    int found = (key != 65535) ? find_player_frame(key) : -1;
    unsigned frame = found >= 0 ? (unsigned)found : 0;
    unsigned hw_fx = p->flip_x ? 1u : 0u;
    unsigned hw_fy = p->flip_y ? 1u : 0u;
    int anchor_x = p->anchor_x, anchor_y = p->anchor_y - p->frame_h + p->frame_h / 2;
    if (p->rot_scale) {
        unsigned drawn;
        frame = pose_frame(frame, p->rotation, &hw_fx, &hw_fy, &drawn);
        if (p->frame_h) pose_center(p, p->matrix, drawn, &anchor_x, &anchor_y);
    }
    if (!p->frame_h) return;
    anchor_y += p->frame_h - p->frame_h / 2;
    prepare_pose(frame);
    sprite_front = sprite_count[VDC0];
    int n = sprite_count[VDC0];
    for (int i=player_frames[2*frame+1]; p->frame_h && i<player_frames[2*frame+3] && n<64; i+=2) {
        unsigned xy = player_pieces[i+1];
        int dx = (int)(xy & 255)-128, dy = (int)(xy >> 8)-128;
        if (hw_fx) dx = -dx-16;
        if (hw_fy) dy = -dy-16-p->frame_h;
        unsigned raw = player_pieces[i];
        unsigned pattern = raw & 0x1fffu;
        unsigned pfx = (raw >> 13) & 1u;
        unsigned pfy = (raw >> 14) & 1u;
        if (pattern >= fixed)
            pattern = fixed + pose_slot*slots + (i-player_frames[2*frame+1])/2;
        int px = anchor_x + dx, py = anchor_y + dy;
        unsigned attr = (p->obj_prio << 4) | ((hw_fx ^ pfx)<<11) | ((hw_fy ^ pfy)<<15);
        if (!sprite_queue(VDC0, px, py, VDC0_PLAYER + pattern, attr)
            && px > -16 && px < WIDTH && py > -16 && py < HEIGHT)
            DROP(DROP_PLAYER);
        n++;
    }
}

static void draw(const StageView *p, const Controls *c, int camera)
{
    int n = 0;

    sprite_begin();
    hud_clear();
    oam_scan(p, 0, 0);
    if (!camera) {
        draw_hud();
        draw_body(p);
        n = sprite_count[VDC0];
        // Draw Cream's companion Cheese if active.
        n = draw_companion_oam(n);
        // Draw boost afterimages and double-jump / attack FX.
        draw_player_fx_oam(p);
        rings_due = 1;
    } else {
        for (int i=0; i<ring_count; i++) {
            int x = rings[2*i]-c->x-8, y = rings[2*i+1]-c->y-16;
            if (x>=WIDTH) continue;
            if (p->rings && p->rings[ring_offset[i]] != 254 && x>-16 && y>-16 && y<HEIGHT) {
                shared_sprite(0,x,y,p->ticks/6%4,1);
            }
        }
    }
}
