#include "global.h"
#include "game/shared/stage/terrain_collision.h"

extern const Collision CollHeader_zone_1_act_1_fg;

void leaf_collision_init(void)
{
    gRefCollision = &CollHeader_zone_1_act_1_fg;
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
