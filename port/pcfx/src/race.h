#pragma once
#include <stdlib.h>
#include "songs.h"

#include "../build/race.h"
#ifndef BINARY_LBA_RACE_BIN
#define BINARY_LBA_RACE_BIN 0
#endif

// The final 32 KiB of the act window is free throughout Leaf Forest 1.
static u8 *race_directory(int id)
{
    return id ? level_start + 0x4c000 : player_dir;
}

static void bind_racer(int id)
{
    active_layout = player_table + 13*PcfxChoices[id];
    player_frames = (const u16 *)race_directory(id);
    player_pieces = player_frames + 2 * (active_layout[3] + 1);
    player_rot_dir = player_pieces + player_frames[2 * active_layout[3] + 1];
}

static COLD int load_racers(void)
{
    if (acts[0].bytes > 0x4c000) return 0;
    for (int id = 0; id < 2; id++) {
        const unsigned *layout = player_table + 13*PcfxChoices[id];
        unsigned sector = BINARY_LBA_PLAYER_BIN + layout[0];
        u8 *dir = race_directory(id);
        if (!load_bank(sector, dir, dir + layout[2]*2048)) return 0;
        sector += layout[2];
        unsigned fixed = RACE_FIXED*128;
        if (!load_bank(sector, level_start, level_start + fixed)) return 0;
        int chip = id ? VDC1 : VDC0;
        vdc_set_vram_write(chip, (id ? VDC1_OBJECT_BASE : VDC0_PLAYER)*64);
        vdc_vram_stream(chip);
        for (unsigned i = 0; i < fixed/2; i++) vdc_vram_put(chip, ((const u16 *)level_start)[i]);
        sector += fixed/2048;
        unsigned rest = race_lengths[PcfxChoices[id]]*2048 - fixed;
        unsigned first = rest > 0x40000 ? 0x40000 : rest;
        if (!load_bank(sector, level_start, level_start + first)) return 0;
        upload(KRAM_PAGE1_BASE + id*0x20000, (u16 *)level_start, first);
        if (rest > first) {
            if (!load_bank(sector + 128, level_start, level_start + rest - first)) return 0;
            upload(KRAM_VDC1_OVERFLOW_ADDR + id*0x7000, (u16 *)level_start, rest - first);
        }
    }
    resident_actors_sector = loaded_character = -1;
    return 1;
}

// VDC0 patterns above both pose slots and below the sprite table.
enum { RACE_PLATE_BASE = 960, RACE_PLATE_COUNT = 5 };
_Static_assert(RACE_PLATE_BASE + 2*RACE_PLATE_COUNT*6 <= 1020, "race plates overlap the SATB");

// All ten selectable panels share a native KING character dictionary.
// A direction tap changes just that player's ten BAT rows.
static COLD int pick_racers(void)
{
    resident_act = -1;
    if (!load_bank(BINARY_LBA_RACE_BIN, level_start, level_start + RACE_UI_SIZE)) {
        errors |= 0x400;
        return 0;
    }
    const u16 *pal = (const u16 *)level_start;
    const u16 *maps = pal + 256;
    const u16 *tiles = maps + 130*32;
    tetsu_set_palette_n(0, pal, 256);
    king_set_bg_size(KING_BG1, KING_BGSIZE_256, KING_BGSIZE_256, 0, 0);
    king_set_bg_mode(0, KING_BGMODE_BAT | KING_BGMODE_256_PAL, 0, 0);
    upload(0, maps, 30*64);
    upload(KRAM_TERRAIN_CG_ADDR, tiles, RACE_PLATES - (unsigned)((const u8 *)tiles - level_start));
    PcfxChoices[0] = 0;
    PcfxChoices[1] = 2;
    unsigned last[2] = {~0u, ~0u};
    int redraw = 3;
    for (;;) {
        game_screen_wait_frame();
        for (int id = 0; id < 2; id++) {
            if (redraw & (1 << id))
                upload((5 + 11*id)*32, maps + (30 + (5*id + PcfxChoices[id])*10)*32, 640);
        }
        if (redraw == 3) {
            title_bg_mode = -1;
            title_write_microprogram_key(1);
        }
        redraw = 0;
        unsigned pressed = 0;
        for (int id = 0; id < 2; id++) {
            unsigned pad = contrlr_pad_read(RACE_PAD(id));
            unsigned held = pad >> 28 == CONTRLR_TYPE_FXPAD ? translate_pad(pad) : 0;
            unsigned tap = held & ~last[id];
            last[id] = held;
            pressed |= tap;
            if (tap & (KEY_LEFT | KEY_RIGHT)) {
                PcfxChoices[id] = (PcfxChoices[id] + (tap & KEY_LEFT ? 4 : 1)) % 5;
                redraw |= 1 << id;
            }
        }
        if (pressed & KEY_B) return 0;
        if (pressed & (KEY_A | KEY_START)) break;
    }
    king_disable_microprogram();
    for (int id = 0; id < 2; id++) {
        const u16 *plate = (const u16 *)(level_start + RACE_PLATES + (id*5 + PcfxChoices[id])*(32 + RACE_PLATE_COUNT*768));
        for (int i = 0; i < 16; i++) set_sprite_color((14+id)*16+i, plate[i]);
        vdc_set_vram_write(VDC0, (RACE_PLATE_BASE + id*RACE_PLATE_COUNT*6)*64);
        vdc_vram_stream(VDC0);
        for (int i = 0; i < RACE_PLATE_COUNT*384; i++) vdc_vram_put(VDC0, plate[16+i]);
    }
    return 1;
}

// Two 128-line cameras in the 240-line active picture. Crop the outer
// eight lines so that nothing is lost at the boundary between the views.
enum { VIEW_H = 128, SEAM = HEIGHT / 2, GOAL = 10, VIEW_ROWS = VIEW_H / 8 + 3 };
typedef struct {
    int x, y, count;
    u8 taken[MAX_RINGS];
} RaceLane;
static LOW_RAM RaceLane lanes[2];
static LOW_RAM StageView opponent_view;
static unsigned race_result, race_last_keys;

static void race_start(void)
{
    memset(lanes, 0, sizeof lanes);
    lanes[0].x = lanes[1].x = -2 * COLS; // Nothing is drawn yet
    second_pose = 65535;
    second_slot = 0;
    race_result = race_last_keys = 0;
    // The background starts at HUD_TOP. Straddle the seam with two
    // one-line borders in otherwise transparent VDC characters.
    vdc_set_vram_write(VDC1, (SEAM - HUD_TOP - 8) * 4);
    vdc_vram_stream(VDC1);
    for (int i = 0; i < 64; i++)
        vdc_vram_put(VDC1, 0x2000 | (HUD_FONT + 47 + i / 32));
}

// Each player owns 32 rows of both 64x64 KING maps and uses them as a ring.
// New stripes never touch a row that is on screen.
static void race_strip(int id, int x, int y, int w, int h)
{
    while (h > 0) {
        int part = 32 - (y & 31);
        if (part > h) part = h;
        bat_row_bias = id * 32 - (y & ~31);
        strip(x, y, w, part);
        y += part;
        h -= part;
    }
    bat_row_bias = 0;
}

static void race_scroll(RaceLane *lane, int x, int y, int id)
{
    int col = x / 8 - 1, row = y / 8 - 1;
    int dx = col - lane->x, dy = row - lane->y;
    if (dx >= COLS || dx <= -COLS || dy >= VIEW_ROWS || dy <= -VIEW_ROWS)
        race_strip(id, col, row, COLS, VIEW_ROWS);
    else {
        if (dx > 0) race_strip(id, lane->x + COLS, row, dx, VIEW_ROWS);
        if (dx < 0) race_strip(id, col, row, -dx, VIEW_ROWS);
        if (dy > 0) race_strip(id, col, lane->y + VIEW_ROWS, COLS, dy);
        if (dy < 0) race_strip(id, col, row, COLS, -dy);
    }
    lane->x = col;
    lane->y = row;
}

// A tagged band and the scenery entry that follows it. See raster.S.
static HBlankBand *race_band(HBlankBand *band, int line, int x, int terrain, int hills, int scenery)
{
    unsigned count = line + RASTER_TOP - 1;
    band[-1].count = count;
    band[0] = (HBlankBand){0x8000 | hills, x & 511, terrain & 511, count};
    band[1] = (HBlankBand){0, (x >> 4) & 511, scenery & 511, RASTER_END};
    return band + 2;
}

static void race_glyph(u16 *cell, unsigned tile)
{
    cell[0] = 0x2000 | tile;
    cell[32] = 0x2000 | (tile + 1);
}

// Plates per player: name, WINNER, DEFEAT, DRAW and the rematch prompt.
static void race_plate(int id, int plate, int x, int y)
{
    for (int i = 0; i < 3; i++)
        sprite_queue(VDC0, x + 32*i, HUD_TOP + id*112 + y,
                     RACE_PLATE_BASE + (id*RACE_PLATE_COUNT + plate)*6 + i*2, 0x100 | (14 + id));
}

static void race_hud(int id)
{
    u16 *row = hud_cells + id * 64;
    int n = lanes[id].count;
    race_glyph(row + 25, 1 + n / 10 * 4);
    race_glyph(row + 26, 1 + n % 10 * 4);
    race_glyph(row + 27, 45); // /
    race_glyph(row + 28, 1 + GOAL / 10 * 4);
    race_glyph(row + 29, 1 + GOAL % 10 * 4);
    if (race_result) {
        race_plate(id, race_result == 3 ? 3 : race_result == 1u << id ? 1 : 2, 152, 20);
        race_plate(id, 4, 152, 84);
    }
}

static void race_frame(void)
{
    PcfxReadOpponent(&opponent_view);
    raster_wait_shown();
    RasterFrame *f = &raster_frames[raster_shown ^ 1];
    HBlankBand *bands = fx_tables[raster_shown ^ 1], *band = bands;
    sprite_begin();
    hud_clear();
    // Queue the plates first so they stay in front of the runners.
    for (int id = 0; id < 2; id++) {
        race_plate(id, 0, 8, 0);
        shared_sprite(1, 180, 16 + id * 112, 0, 1);
    }
    for (int id = 0; id < 2; id++) {
        StageView *p = id ? &opponent_view : &player;
        RaceLane *lane = &lanes[id];
        int origin = id ? SEAM : SEAM - VIEW_H;
        int x = clamp(p->x - WIDTH/2, MAX_X);
        int y = clamp(p->y - VIEW_H/2, map_height*96 - VIEW_H);
        race_scroll(lane, x, y, id);
        // The ring of rows wraps at most once within a view.
        int top = id ? SEAM : 0, end = id ? HEIGHT : SEAM, wrap = origin + 256 - (y & 255);
        int sy = id * 256 + (y & 255) - origin;
        // The hills repeat every 240 lines and must not cross line 512.
        int hills = id ? HEIGHT - SEAM : VIEW_H - SEAM, scenery = (y >> 8) - origin;
        if (wrap <= top) sy -= 256;
        if (id) band = race_band(band, SEAM, x, sy, hills, scenery);
        else {
            f->scroll[0][1] = hills;
            f->scroll[1][0] = f->scroll[2][0] = x & 511;
            f->scroll[1][1] = f->scroll[2][1] = sy & 511;
            *band++ = (HBlankBand){0, (x >> 4) & 511, scenery & 511, RASTER_END};
        }
        if (wrap > top && wrap < end) // The interrupt only follows visible lines.
            band = race_band(band, wrap, x, sy - 256, hills, scenery);
        // Submit the local runner first so it wins opaque overlaps.
        for (int other = 0; other < 2; other++) {
            int runner = id ^ other;
            const StageView *body = runner ? &opponent_view : &player;
            if (other && (abs(body->x - p->x) < 4 && abs(body->y - p->y) < 4)) continue;
            if (body->x < x - 32 || body->x >= x + WIDTH + 32) continue;
            StageView shown = *body;
            shown.anchor_x += body->x - x;
            shown.anchor_y += body->y - y + origin;
            shown.obj_prio = 0;
            bind_racer(runner);
            draw_body(&shown, runner, origin, origin + VIEW_H);
        }
        if (p->dead) race_result |= 1u << (1 - id);
        for (int i = 0; i < ring_count; i++) {
            int rx = rings[2*i], ry = rings[2*i+1];
            if (lane->taken[i] || rx < x - 8 || rx >= x + WIDTH + 8) continue;
            if (!p->dead && lane->count < GOAL && abs(rx - p->x) <= 14 && abs(ry - 8 - p->y) <= 22) {
                lane->taken[i] = 1;
                PcfxAudioTrigger(SE_RING);
                if (++lane->count == GOAL) race_result |= 1u << id;
            } else if (ry >= y + 16 && ry <= y + VIEW_H)
                shared_sprite(0, rx-x-8, ry-y+origin-16, player.ticks/6%4, 1);
        }
    }

    race_hud(0);
    race_hud(1);
    if (race_result) race_last_keys = pcfx_keys() | PcfxSecondKeys;
    stage_background(200);
    f->scroll[0][0] = player.ticks >> 3 & 255;
    f->bands = bands;
    f->count = band - bands;
    f->split = 1;
    raster_start();
    raster_avoid_blank();
    hud_commit();
    sprite_commit_sat(VDC0);
    sprite_commit_sat(VDC1);
    raster_pending = 1;
}
