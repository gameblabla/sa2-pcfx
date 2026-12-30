#include "global.h"
#include "game/shared/stage/terrain_collision.h"

#ifdef PCFX_DISC
extern u8 level_start[];
const u16 *act_metatiles(void) { return (const u16 *)gRefCollision->metatiles; }
const u16 *act_grid(int layer) { return gRefCollision->map[layer]; }
#define FIRST_COLLISION (*(const Collision *const *)level_start)
#else
extern const Collision CollHeader_zone_1_act_1_fg;
#define FIRST_COLLISION (&CollHeader_zone_1_act_1_fg)
#endif

void leaf_collision_init(void)
{
    gRefCollision = FIRST_COLLISION;
    // The metatile cache holds only coordinate quotients and remainders.
    // It remains valid across restarts without a GBA DMA reset.
}

int leaf_solid(int layer, int x, int y, int ignore_platforms)
{
    if ((unsigned)x >= gRefCollision->pxWidth || (unsigned)y >= gRefCollision->pxHeight)
        return 0;
    int h = sub_801EC3C(y, x, layer | (ignore_platforms ? 0x80 : 0));
    if (h == 0 || h == 8)
        return h == 8;
    return h > 0 ? (y & 7) >= h : (y & 7) < h + 8;
}
