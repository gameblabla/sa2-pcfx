#pragma once
#include <stdlib.h>
#include "songs.h"

// Two 128-line cameras in the 240-line active picture. Crop the outer
// eight lines so that nothing is lost at the boundary between the views.
enum { VIEW_H = 128, SEAM = HEIGHT / 2, GOAL = 10, VIEW_ROWS = VIEW_H / 8 + 3 };
typedef struct {
    int x, y, base, count;
    u8 taken[MAX_RINGS];
} RaceLane;
static LOW_RAM RaceLane lanes[2];
static LOW_RAM StageView opponent_view;
static unsigned race_result, race_last_keys;

static void race_start(void)
{
    memset(lanes, 0, sizeof lanes);
    lanes[0].base = lanes[1].base = -100;
    second_pose = 65535;
    second_slot = 2;
    race_result = race_last_keys = 0;
    // The background starts at HUD_TOP. Straddle the seam with two
    // one-line borders in otherwise transparent VDC characters.
    vdc_set_vram_write(VDC1, (SEAM - HUD_TOP - 8) * 4);
    vdc_vram_stream(VDC1);
    for (int i = 0; i < 64; i++)
        vdc_vram_put(VDC1, 0x2000 | (HUD_FONT + 61 + i / 32));
}

// Each player owns 32 rows of both 64x64 KING maps. Slide the cached
// window until the next stripe would enter the other player's rows.
static int race_scroll(RaceLane *lane, int x, int y, int id)
{
    int col = x / 8 - 1, row = y / 8 - 1;
    int dx = col - lane->x, dy = row - lane->y;
    if (row < lane->base || row + VIEW_ROWS > lane->base + 32) {
        lane->base = row - 6;
        dx = COLS;
    }
    bat_row_bias = id * 32 - lane->base;
    if (dx >= COLS || dx <= -COLS || dy >= VIEW_ROWS || dy <= -VIEW_ROWS)
        strip(col, row, COLS, VIEW_ROWS);
    else {
        if (dx > 0) strip(lane->x + COLS, row, dx, VIEW_ROWS);
        if (dx < 0) strip(col, row, -dx, VIEW_ROWS);
        if (dy > 0) strip(col, lane->y + VIEW_ROWS, COLS, dy);
        if (dy < 0) strip(col, row, COLS, -dy);
    }
    lane->x = col;
    lane->y = row;
    int scroll = y + bat_row_bias * 8;
    bat_row_bias = 0;
    return scroll;
}

static void race_glyph(u16 *cell, unsigned tile)
{
    cell[0] = 0x2000 | tile;
    cell[32] = 0x2000 | (tile + 1);
}

static void race_hud(int id)
{
    u16 *row = hud_cells + id * 64;
    int n = lanes[id].count;
    race_glyph(row + 2, 45); // P
    race_glyph(row + 3, 5 + id * 4);
    shared_sprite(1, 180, 16 + id * 112, 0, 1);
    race_glyph(row + 25, 1 + n / 10 * 4);
    race_glyph(row + 26, 1 + n % 10 * 4);
    race_glyph(row + 27, 47); // /
    race_glyph(row + 28, 1 + GOAL / 10 * 4);
    race_glyph(row + 29, 1 + GOAL % 10 * 4);
    if (race_result == 3) {
        race_glyph(row + 14, 55);
        race_glyph(row + 15, 57);
        race_glyph(row + 16, 59);
        race_glyph(row + 17, 49);
    } else if (race_result == 1u << id) {
        for (int i = 0; i < 3; i++) race_glyph(row + 14 + i, 49 + 2*i);
    }
}

static void race_frame(void)
{
    PcfxReadOpponent(&opponent_view);
    raster_wait_shown();
    RasterFrame *f = &raster_frames[raster_shown ^ 1];
    HBlankBand *bands = fx_tables[raster_shown ^ 1];
    sprite_begin();
    hud_clear();
    for (int id = 0; id < 2; id++) {
        StageView *p = id ? &opponent_view : &player;
        RaceLane *lane = &lanes[id];
        int origin = id ? SEAM : SEAM - VIEW_H;
        int x = clamp(p->x - WIDTH/2, MAX_X);
        int y = clamp(p->y - VIEW_H/2, map_height*96 - VIEW_H);
        int sy = race_scroll(lane, x, y, id) - origin;
        if (!id) {
            f->scroll[1][0] = f->scroll[2][0] = x & 511;
            f->scroll[1][1] = f->scroll[2][1] = sy & 511;
            bands[0] = (HBlankBand){0, (x >> 4) & 511, (y >> 8) - origin, 0};
        } else {
            bands[1] = (HBlankBand){0x8000 | SEAM, x & 511, sy & 511, RASTER_TOP + SEAM - 1};
            bands[2] = (HBlankBand){0, (x >> 4) & 511, ((y >> 8) - origin) & 511, RASTER_END};
        }
        // Submit the local runner first so it wins opaque overlaps.
        for (int other = 0; other < 2; other++) {
            int runner = id ^ other;
            StageView *body = runner ? &opponent_view : &player;
            if (other && (abs(body->x - p->x) < 4 && abs(body->y - p->y) < 4)) continue;
            if (body->x < x - 32 || body->x >= x + WIDTH + 32) continue;
            body->anchor_x = body->x - x;
            body->anchor_y = body->y - y + origin + body->frame_h / 2;
            body->obj_prio = 0;
            draw_body(body, runner, origin, origin + VIEW_H);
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
    f->scroll[0][1] = 0;
    f->bands = bands;
    f->count = 2;
    f->split = 1;
    raster_start();
    raster_avoid_blank();
    hud_commit();
    sprite_commit_sat(VDC0);
    sprite_commit_sat(VDC1);
    raster_pending = 1;
}
