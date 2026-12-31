#pragma once

#include "memory.h"
#include "leaf.h"

#ifdef PCFX_DISC
static const unsigned short *terrain_lookup;
static int map_width, map_height;
const unsigned short *act_metatiles(void);
const unsigned short *act_grid(int layer);
#define Map_zone_1_act_1_fg0 act_grid(0)
#define Map_zone_1_act_1_fg1 act_grid(1)
#else
enum { map_width = 206, map_height = 32 };
extern const unsigned short Metatiles_zone_1_act_1_fg[];
#define act_metatiles() Metatiles_zone_1_act_1_fg
extern const unsigned short Map_zone_1_act_1_fg0[], Map_zone_1_act_1_fg1[];
#endif
enum { WIDTH = 256, HEIGHT = 240,
       COLS = 35, ROWS = 33 };
#define MAX_X (map_width*96-WIDTH)
#define MAX_Y (map_height*96-HEIGHT)

static inline unsigned cell(const unsigned short *grid, int x, int y)
{
    if ((unsigned)x >= (unsigned)map_width*12 || (unsigned)y >= (unsigned)map_height*12)
        return 0;
    unsigned tile = grid[y/12*map_width + x/12];
    unsigned descriptor = act_metatiles()[tile*144 + y%12*12 + x%12];
    return (descriptor & 0xf000) | (terrain_lookup[descriptor & 4095] & 4095);
}

// Writes a run of cells to KING's maps. Provided by the renderer.
static void put_run(unsigned address, int step, const unsigned short *data, int count);
// The loaded characters, laid out like KING's maps. In world_cover, bit n tells
// whether the cell on layer n can hide a sprite.
static LOW_RAM unsigned short world_tiles[2][64*64];
static LOW_RAM unsigned char world_cover[64*64];

// One row or column of a layer, up to COLS cells long.
static int bat_row_bias;

static void run(int layer, int x, int y, int vertical, int count)
{
    const unsigned short *grid = layer ? Map_zone_1_act_1_fg1 : Map_zone_1_act_1_fg0;
    const unsigned short *metatiles = act_metatiles(), *source = 0;
    unsigned width = (unsigned)map_width*12, height = (unsigned)map_height*12;
    unsigned address = (unsigned)((y+bat_row_bias)&63)*64 + (unsigned)(x&63), in_metatile = 0, across = 0;
    const unsigned short *place = 0; // In the grid of metatiles
    int step = vertical ? 64 : 1, stride = vertical ? 12 : 1;
    unsigned char bit = (unsigned char)(1 << layer), *cover = world_cover + address;
    unsigned short *tile = world_tiles[layer] + address;
    // Cells until the map wraps back to its first row or column.
    int before_wrap = 64 - ((vertical ? y+bat_row_bias : x) & 63);
    unsigned short data[COLS];
    for (int i = 0; i < count; i++) {
        unsigned value = 0, covers = 0;
        if ((unsigned)x < width && (unsigned)y < height) {
            if (!in_metatile) {
                unsigned along = 0;
                if (place) place += vertical ? map_width : 1;
                else {
                    unsigned mx = (unsigned)x/12, my = (unsigned)y/12;
                    unsigned cx = (unsigned)x - mx*12, cy = (unsigned)y - my*12;
                    place = grid + my*(unsigned)map_width + mx;
                    across = vertical ? cx : cy*12;
                    along = vertical ? cy : cx;
                }
                source = metatiles + (*place << 7) + (*place << 4) + across + along*(unsigned)stride;
                in_metatile = 12 - along;
            }
            unsigned descriptor = *source;
            unsigned found = terrain_lookup[descriptor & 4095];
            value = (descriptor & 0xf000) | (found & 4095);
            covers = found >> 15; // Worked out by tools/acts.py
            source += stride;
            in_metatile--;
        }
        data[i] = (unsigned short)value;
        if (i == before_wrap) {
            cover -= 64*step;
            tile -= 64*step;
        }
        *tile = value & 4095;
        tile += step;
        *cover = covers ? *cover | bit : *cover & ~bit;
        cover += step;
        if (vertical) y++;
        else x++;
    }
    address += (unsigned)layer*4096;
    if (count > before_wrap) {
        put_run(address, step, data, before_wrap);
        put_run(address + (unsigned)(before_wrap*step) - 64u*(unsigned)step, step, data + before_wrap, count - before_wrap);
    } else
        put_run(address, step, data, count);
}

static void strip(int x, int y, int w, int h)
{
    for (int layer = 0; layer < 2; layer++) {
        if (w < h) for (int i = 0; i < w; i++) run(layer, x + i, y, 1, h);
        else for (int j = 0; j < h; j++) run(layer, x, y + j, 0, w);
    }
}

static int left = -100, top = -100;

static inline void invalidate_world(void)
{
    left = top = -100;
}

static void update(int px, int py)
{
    int x = px/8-1, y = py/8-1;
    int dx = x-left, dy = y-top;
    if (dx >= COLS || dx <= -COLS || dy >= ROWS || dy <= -ROWS) {
        strip(x, y, COLS, ROWS);
    } else {
        if (dx > 0) strip(left+COLS, y, dx, ROWS);
        if (dx < 0) strip(x, y, -dx, ROWS);
        if (dy > 0) strip(x, top+ROWS, COLS, dy);
        if (dy < 0) strip(x, y, COLS, -dy);
    }
    left = x;
    top = y;
}
