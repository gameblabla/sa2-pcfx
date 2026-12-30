#pragma once
#include "leaf.h"

#ifdef PCFX_DISC
const unsigned short *act_metatiles(void);
const unsigned short *act_grid(int layer);
#define Map_zone_1_act_1_fg0 act_grid(0)
#define Map_zone_1_act_1_fg1 act_grid(1)
#else
extern const unsigned short Metatiles_zone_1_act_1_fg[];
#define act_metatiles() Metatiles_zone_1_act_1_fg
extern const unsigned short Map_zone_1_act_1_fg0[], Map_zone_1_act_1_fg1[];
#endif
enum { WIDTH = 256, HEIGHT = 240, MAX_X = 206*96-WIDTH, MAX_Y = 32*96-HEIGHT,
       COLS = 35, ROWS = 33 };

static unsigned cell(const unsigned short *grid, int x, int y)
{
    if ((unsigned)x >= 206*12 || (unsigned)y >= 32*12)
        return 0;
    unsigned tile = grid[y/12*206 + x/12];
    unsigned descriptor = act_metatiles()[tile*144 + y%12*12 + x%12];
    return (descriptor & 0xf000) | terrain_lookup[descriptor & 4095];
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

static void update(int px, int py)
{
    static int left = -100, top = -100;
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
