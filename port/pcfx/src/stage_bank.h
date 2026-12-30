#pragma once

static const u16 *animation;
static unsigned terrain_frame;
static const u16 *mask_offsets;
static const unsigned char *mask_rows;

static const u16 *terrain_update(unsigned ticks)
{
    if (!animation[2]) return 0;
    unsigned frame = ticks / animation[3] % animation[2];
    if (frame == terrain_frame) return 0;
    terrain_frame = frame;
    if (!frame) return terrain_lookup + 4096 + animation[0]*16;
    return animation + 4 + (frame-1)*(animation[1]/2);
}

static int load_act(unsigned index)
{
    if (index >= sizeof acts / sizeof acts[0]) return 0;
    unsigned bytes = acts[index].bytes;
    if (bytes < 2048 || bytes > 0x54000 || (bytes & 2047)) return 0;
    if (!load_bank(BINARY_LBA_LEVEL_BIN + acts[index].sector, level_start, level_start + bytes)
        || bytes < 40 || !read_entities(level_start, bytes)) return 0;
    unsigned collision = read32(level_start) - ACT_BASE;
    if (collision > bytes-36) return 0;
    unsigned dimensions = read32(level_start+collision+24);
    map_width = dimensions & 65535;
    map_height = dimensions >> 16;
    if (map_width < 3 || map_height < 3) return 0;
    unsigned offset = read32(level_start+32) - ACT_BASE;
    terrain_bytes = read32(level_start+36);
    if (offset > bytes || (offset & 2047) || !terrain_bytes || terrain_bytes > 4096*32
        || (terrain_bytes & 31) || bytes-offset < 8192+terrain_bytes) return 0;
    unsigned scene = offset + 8192 + terrain_bytes;
    if (bytes-scene < 4+512+8192) return 0;
    scenery_bytes = read32(level_start+scene);
    if (!scenery_bytes || scenery_bytes > 2048*32 || (scenery_bytes & 31)
        || scenery_bytes > bytes-scene-4-512-8192) return 0;
    colors = (const u16 *)(level_start+scene+4);
    sky = colors+256;
    scenery = sky+4096;
    unsigned end = scene + 8708 + scenery_bytes;
    if (bytes-end < 8) return 0;
    animation = (const u16 *)(level_start+end);
    unsigned first = animation[0], stride = animation[1], count = animation[2];
    if (count && (!animation[3] || !stride || (stride & 31)
        || first*32 + stride != terrain_bytes || (count-1)*stride > bytes-end-8)) return 0;
    unsigned extra = count ? (count-1)*stride : 0;
    unsigned masks = (terrain_bytes + extra)/32;
    if (end + 8 + extra + masks*2 + 8 > bytes) return 0;
    mask_offsets = animation + 4 + extra/2;
    mask_rows = (const unsigned char *)(mask_offsets + masks);
    terrain_lookup = (const unsigned short *)(level_start+offset);
    return 1;
}

// SA2 reserves four IDs per zone. The archive omits the fourth slot.
// The last archive record is the unused final map.
enum { PLAYABLE_ACTS = sizeof acts / sizeof acts[0] - 1 };
static int resident_act = -1;

static int ensure_act(unsigned level)
{
    if (level >= PLAYABLE_ACTS + PLAYABLE_ACTS/3 || level % 4 == 3) return 0;
    unsigned index = level / 4 * 3 + level % 4;
    if (resident_act != (int)index) {
        // A short CD transfer can already have overwritten the old image.
        resident_act = -1;
        if (!load_act(index)) return 0;
        resident_act = index;
    }
    bind_act(index);
    return 1;
}
