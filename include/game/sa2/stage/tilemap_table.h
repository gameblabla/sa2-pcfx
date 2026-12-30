#ifndef GUARD_TILEMAP_TABLE_H
#define GUARD_TILEMAP_TABLE_H

#include "tilemap.h"

#if PLATFORM_PCFX
extern const Tilemap *gTilemaps[];
#else
extern const Tilemap *const gTilemaps[];
#endif

#endif // GUARD_TILEMAP_TABLE_H
