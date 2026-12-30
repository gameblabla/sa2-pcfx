#include "global.h"
#include "game/sa2/stage/spawn_positions.h"
#include "game/sa2/stage/tilemap_table.h"
#include "game/globals.h"
#include "constants/zones.h"
#include "constants/sa2/tilemaps.h"
#include "game/shared/stage/terrain_collision.h"

#ifdef PCFX_DISC
extern u8 level_start[];
const u16 *act_metatiles(void) { return (const u16 *)gRefCollision->metatiles; }
const u16 *act_grid(int layer) { return gRefCollision->map[layer]; }
void bind_act(unsigned index)
{
    unsigned level = LEVEL_INDEX(index / 3, index % 3);
    const Tilemap *const *headers = (const Tilemap *const *)(level_start + 4);
    // Every load reuses the same addresses. Retire the previous aliases.
    for (unsigned i = 0; i < NUM_LEVEL_IDS; i++)
        gCollisionTable[i] = NULL;
    for (unsigned i = 0; i < TM_EMPTY_93; i++)
        gTilemaps[i] = NULL;
    gCurrentLevel = level;
    gRefCollision = gCollisionTable[level] = *(const Collision *const *)level_start;
    for (unsigned i = 0; i < 3; i++)
        gTilemaps[TM_LEVEL_METATILES_0(level) + i] = headers[i];
    gTilemapsRef = (Tilemap **)gTilemaps;
}
#define ACTIVE_COLLISION gCollisionTable[gCurrentLevel]
#else
extern const Collision CollHeader_zone_1_act_1_fg;
#define ACTIVE_COLLISION (&CollHeader_zone_1_act_1_fg)
#define gCurrentLevel 0
#endif

void act_spawn(int *x, int *y)
{
    gRefCollision = ACTIVE_COLLISION;
    *x = gSpawnPositions[gCurrentLevel][0];
    *y = gSpawnPositions[gCurrentLevel][1];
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
