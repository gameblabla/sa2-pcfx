#pragma once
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

static unsigned cell(const unsigned short *grid, int x, int y)
{
    if ((unsigned)x >= (unsigned)map_width*12 || (unsigned)y >= (unsigned)map_height*12)
        return 0;
    unsigned tile = grid[y/12*map_width + x/12];
    unsigned descriptor = act_metatiles()[tile*144 + y%12*12 + x%12];
    return (descriptor & 0xf000) | terrain_lookup[descriptor & 4095];
}

// The character numbers of a few cells in one row.
static inline void cells(const unsigned short *grid, int x, int y, int count, unsigned *out)
{
    if ((unsigned)y >= (unsigned)map_height*12) {
        while (count--) *out++ = 0;
        return;
    }
    unsigned my = (unsigned)y/12, mx = (unsigned)x/12, column = (unsigned)x - mx*12;
    const unsigned short *tiles = act_metatiles() + ((unsigned)y - my*12)*12;
    const unsigned short *source = grid + my*map_width, *row = 0;
    for (; count--; x++) {
        if ((unsigned)x >= (unsigned)map_width*12) {
            // Left of the map x turns up at 0 again.
            mx = 0;
            column = 0;
            row = 0;
            *out++ = 0;
            continue;
        }
        if (!row) row = tiles + source[mx]*144;
        *out++ = terrain_lookup[row[column] & 4095] & 4095;
        if (++column == 12) {
            column = 0;
            mx++;
            row = 0;
        }
    }
}

static void put(unsigned address, unsigned value);

static void strip(int x, int y, int w, int h)
{
    for (int j = y; j < y+h; ++j) {
        for (int i = x; i < x+w; ++i) {
            unsigned addr = (j&63)*64 + (i&63);
            put(addr, cell(Map_zone_1_act_1_fg0, i, j));
            put(4096+addr, cell(Map_zone_1_act_1_fg1, i, j));
        }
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
