#pragma once

// The original world task supplies one 8.8 transform per visible line.
// Both maps stay resident. The final 48 KiB of the act window holds the
// 1024-square floor as an indexed map and KING byte-ordered characters.
enum { FLOOR_OFFSET = 0x48000, FLOOR_ROWS = 13, FLOOR_COLS = 30 };
typedef struct {
    short pa, pb, pc, pd;
    int x, y;
} SpecialLine;

static int special_ready;

void PcfxSpecialStageEnter(unsigned character, unsigned zone)
{
    if (zone >= 7 || character >= 5) { errors |= 0x8000; return; }
    PcfxSceneEnter(SCENE_SPECIAL + character);
    if (!scene_active) return;
    special_active = 1;
    special_ready = 0;
    unsigned id = TM_SPECIAL_STAGE_1 + zone * 2;
    unsigned bytes = screens[id].bytes;
    u8 *floor = level_start + FLOOR_OFFSET;
    if (bytes > 0x54000 - FLOOR_OFFSET || bytes < 544 + 32768
        || !load_bank(BINARY_LBA_SCREENS_BIN + screens[id].sector, floor, floor + bytes)
        || read32(floor) != 128 || read32(floor+4) != 128 || read32(floor+8) != 8
        || read32(floor+12) > bytes - 544 - 32768) {
        errors |= 0x8000;
        return;
    }
    memcpy(scene_pal, floor + 32, 512);
    // BG1 alternates between two 240x104 buffers, starting at line 56.
    // Tile 390 is transparent above the horizon and outside the viewport.
    static const u16 blank[32];
    for (unsigned n = 0; n < 2; n++) {
        unsigned first = n * SCENE_CG_WORDS / 32;
        unsigned empty = first + FLOOR_COLS * FLOOR_ROWS;
        upload(0x2000 + empty * 32, blank, sizeof blank);
        king_set_kram_write(scene_bat[1][n] << 10, 1);
        king_kram_stream();
        for (unsigned y = 0; y < 64; y++)
            for (unsigned x = 0; x < 64; x++) {
                unsigned row = y - (SCENE_TOP + 56)/8, col = x - SCENE_LEFT/8;
                king_kram_put(row < FLOOR_ROWS && col < FLOOR_COLS ? first + row*FLOOR_COLS + col : empty);
            }
    }
    special_ready = 1;
}

static inline unsigned floor_sample(const u16 *map, const u8 *tiles, unsigned x, unsigned y)
{
    unsigned tile = map[((y >> 4) & 0x3f80) | ((x >> 11) & 127)];
    return tiles[(tile << 6) | ((y >> 5) & 56) | (((x >> 8) & 7) ^ 1)];
}

void PcfxSpecialProject(const void *transforms, unsigned horizon, int x, int y, unsigned angle)
{
    if (!special_ready || !special_active) return;
    // A stationary camera or pause can keep the previously latched BAT.
    static int last_x, last_y;
    static unsigned last_angle;
    if (scene_depth[1] == 8 && x == last_x && y == last_y && angle == last_angle) return;
    last_x = x;
    last_y = y;
    last_angle = angle;
    const SpecialLine *lines = transforms;
    const u16 *map = (const u16 *)(level_start + FLOOR_OFFSET + 544);
    const u8 *tiles = (const u8 *)(map + 128*128);
    unsigned next = scene_buffer[1] ^ 1;
    king_set_kram_write(0x2000 + next * SCENE_CG_WORDS, 1);
    king_kram_stream();
    for (unsigned top = 56; top < 160; top += 8)
        for (unsigned left = 0; left < 240; left += 8)
            for (unsigned y = top; y < top+8; y++) {
                if (y < horizon) {
                    for (int i = 0; i < 4; i++) king_kram_put(0);
                    continue;
                }
                const SpecialLine *r = lines + y;
                unsigned u = r->x + left*r->pa, v = r->y + left*r->pc;
                for (int i = 0; i < 4; i++) {
                    unsigned hi = floor_sample(map, tiles, u, v);
                    u += r->pa; v += r->pc;
                    king_kram_put((hi << 8) | floor_sample(map, tiles, u, v));
                    u += r->pa; v += r->pc;
                }
            }
    scene_buffer[1] = next;
    scene_flip[1] = 1;
    scene_depth[1] = 8;
}

void PcfxSpecialStageExit(void)
{
    special_active = special_ready = 0;
}
