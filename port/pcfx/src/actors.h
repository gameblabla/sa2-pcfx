#pragma once
#include <pcfx/vdc.h>
#include "play.h"
#include "entities.h"
#include "sat.h"
#include "kram_map.h"

static void init_actors(void)
{
    vdc_init_5MHz(VDC0);
    vdc_init_5MHz(VDC1);
    tetsu_set_vdc_palette(0,256);
    for (unsigned i=0; i<sizeof actor_colors/2; i++) tetsu_set_palette(256+i,actor_colors[i]);
    vdc_set_vram_write(VDC0,0);
    for (unsigned i=0; i<sizeof actor_tiles/2; i++)
        vdc_vram_write(VDC0,actor_tiles[i]);
    vdc_setreg(VDC0,VDC_REG_CR,VDC_CR_SB);
    vdc_setreg(VDC0,VDC_REG_DCR,VDC_DCR_SATB_AUTO);
}

// VDC1 wins opaque overlaps. Submit the HUD first and let either chip
// absorb shared tiles when the preferred SAT or scanline is full.
static int shared_sprite(int front, int x, int y, unsigned pattern, unsigned attr)
{
    if (front && sprite_queue(VDC1, x, y, VDC1_OBJECT_PATTERNS + pattern, attr)) return 1;
    if (sprite_queue(VDC0, x, y, pattern, attr)) return 1;
    return !front && sprite_queue(VDC1, x, y, VDC1_OBJECT_PATTERNS + pattern, attr);
}

// Bits 4-5 are software-only until the SAT is clipped.
static unsigned terrain_priority(const u16 *entry) { return (entry[4] >> 6) & 0x30; }

// The engine publishes extended OAM in display order. Each HUD entry
// references a complete preconverted frame through its logical OBJ slot.
static int draw_hud(const StageView *view)
{
    const unsigned short *entry = view->oam;
    int n = 0;
    for (unsigned i = 0; i < 128; i++, entry += 6) {
        int x = (short)entry[0], y = (short)entry[1];
        if (x >= WIDTH || y >= HEIGHT || x <= -64 || y <= -32 || (entry[2] & 3) == 2) continue;
        unsigned key = view->keys[entry[4] & 1023];
        for (unsigned j = 0; j < sizeof hud_frames / sizeof *hud_frames; j += 6) {
            const unsigned short *f = hud_frames + j;
            unsigned candidate = f[0] | ((unsigned)f[1] << 16);
            if (candidate > key) break;
            if (candidate != key) continue;
            for (int k = 0; k < f[5] && n < 48; k++) {
                n += shared_sprite(1, x + 16*(k%f[4]), y + 16*(k/f[4]), f[2]+k, f[3]);
            }
            break;
        }
    }
    return n;
}

static const u16 *player_frames, *player_pieces, *player_rot_dir;
static unsigned cached_pose = 65535, pose_slot;
static unsigned cached_comp = 65535, comp_slot;
static int loaded_character = -1;
static unsigned active_layout[13]; /* sector, total_sec, dir_sec, total_frames, fixed, slots, base, rot_cnt, rot_steps, key_base, comp_key_base, comp_first, comp_count */

static void select_player_layout(unsigned ch)
{
    if (ch >= 5) ch = 0;
    for (int i = 0; i < 13; i++) active_layout[i] = player_table[ch * 13 + i];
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
        king_set_kram_read(0x80000000u + (pattern-fixed)*64, 1);
        king_kram_stream();
        unsigned slot = fixed + pose_slot*slots + (i-first)/2;
        vdc_set_vram_write(VDC0, sizeof actor_tiles/2 + slot*64);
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
        vdc_set_vram_write(VDC0, sizeof actor_tiles/2 + slot*64);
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

static int draw_companion_oam(const StageView *view, int n)
{
    unsigned comp_count = active_layout[12];
    if (!comp_count) return n;
    unsigned comp_base = active_layout[10];
    unsigned comp_first = active_layout[11];
    unsigned fixed = active_layout[4], slots = active_layout[5];
    unsigned pal = cheese_palette[0];
    const unsigned short *entry = view->oam;
    for (unsigned i = 0; i < 128 && n < 64; i++, entry += 6) {
        int x = (short)entry[0], y = (short)entry[1];
        if (x >= WIDTH || y >= HEIGHT || x <= -32 || y <= -32 || (entry[2] & 3) == 2) continue;
        unsigned key = view->keys[entry[4] & 1023];
        if (key < comp_base || key >= comp_base + 1600u) continue;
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
            sprite_queue(VDC0, x + 12 + dx, y + 24 + dy, sizeof actor_tiles / 128 + pattern,
                   pal | terrain_priority(entry) | (((flip & 1) ^ pfx) << 11) | ((((flip >> 1) & 1) ^ pfy) << 15));
            n++;
        }
    }
    return n;
}

static void draw_rings_oam(const StageView *view)
{
    const unsigned short *entry = view->oam;
    // SA2_ANIM_RING tile keys: 4 consecutive 16x16 (4-tile) frames.
    enum { RING_KEY_BASE = 121277, RING_KEY_LAST = 121289 };
    for (unsigned i = 0; i < 128; i++, entry += 6) {
        int x = (short)entry[0], y = (short)entry[1];
        if (x >= WIDTH || y >= HEIGHT || x <= -16 || y <= -16 || (entry[2] & 3) == 2) continue;
        unsigned key = view->keys[entry[4] & 1023];
        if (key < RING_KEY_BASE || key > RING_KEY_LAST || ((key - RING_KEY_BASE) & 3)) continue;
        shared_sprite(0, x, y, (key - RING_KEY_BASE) >> 2, 1 | terrain_priority(entry));
    }
}

static void draw(const StageView *p, const Controls *c, int camera)
{
    int n = 0;

    sprite_begin();
    if (!camera) {
        // SA2 reserves the first OBJ slots for the single-player body.
        unsigned raw_key = p->keys[0];
        unsigned key_base = active_layout[9];
        unsigned key = (raw_key >= key_base && raw_key != 65535) ? (raw_key - key_base) : 65535;
        unsigned base_count = active_layout[6];
        unsigned fixed = active_layout[4], slots = active_layout[5];
        unsigned rot_steps = active_layout[8];
        unsigned lo = 0, hi = base_count;
        while (lo < hi) {
            unsigned mid = (lo + hi) / 2;
            if (player_frames[2*mid] < key) lo = mid + 1;
            else hi = mid;
        }

        unsigned frame = lo < base_count && player_frames[2*lo] == key && key != 65535 ? lo : 0;
        unsigned base_key = player_frames[2*frame];
        unsigned hw_fx = p->flip_x ? 1u : 0u;
        unsigned hw_fy = p->flip_y ? 1u : 0u;
        if (p->rot_scale && p->rotation && rot_steps) {
            // Exact N-angle x 4-flip symmetry matching GBA TransformSprite.
            // N = 2 * (rot_steps + 1): 16 angles (rot_steps=7) or 8 angles (rot_steps=3).
            unsigned n_angles = 2u * (rot_steps + 1u);
            unsigned half = rot_steps + 1u;
            unsigned a = ((((unsigned)p->rotation * n_angles) + 128u) >> 8) & (n_angles - 1u);
            if (a) {
                if (hw_fx ^ hw_fy) a = (n_angles - a) & (n_angles - 1u);
                if (a >= half) { a -= half; hw_fx ^= 1u; hw_fy ^= 1u; }
                if (a) {
                    unsigned rot_frame = resolve_rotated_frame(base_key, a, frame);
                    if (rot_frame != frame) frame = rot_frame;
                    else { hw_fx = p->flip_x ? 1u : 0u; hw_fy = p->flip_y ? 1u : 0u; }
                }
            }
        }
        if (p->frame_h) prepare_pose(frame);
        draw_hud(p);
        n = sprite_count[VDC0];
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
            sprite_queue(VDC0, p->anchor_x + dx, p->anchor_y + dy, sizeof actor_tiles/128+pattern,(p->obj_prio << 4) | ((hw_fx ^ pfx)<<11) | ((hw_fy ^ pfy)<<15));
            n++;
        }
        // Draw Cream's companion Cheese if active.
        n = draw_companion_oam(p, n);
        // Draw static, scattered, and magnetic rings from live SA2 OAM (exact offsetX=8, offsetY=16).
        draw_rings_oam(p);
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
