#pragma once
#include "frames.h"

// Indexed by the engine's logical 32-byte VRAM slots.
extern unsigned PcfxTileKeys[VRAM_SIZE / 32];

static inline void PcfxBindTiles(void *dest, unsigned key, unsigned count)
{
    unsigned offset = (uintptr_t)dest - (uintptr_t)VRAM;
    unsigned slot = offset / 32;
    unsigned step = 1 + (key >> 31);
    if (offset >= VRAM_SIZE || offset % 32 || count > (VRAM_SIZE / 32 - slot) / step)
        return;
    for (unsigned i = 0; i < count; i++)
        PcfxTileKeys[slot + i * step] = key + i;
}
