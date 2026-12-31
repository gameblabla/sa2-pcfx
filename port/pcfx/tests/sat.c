#include <assert.h>
#include <string.h>

typedef unsigned short u16;
typedef unsigned char u8;
#define PCFX_DISC
#include "world.h"
#define VDC0 0
#define VDC1 1
#define VDC_CR_SB 0x40
#define VDC_DCR_SATB_AUTO 0x10
#define vdc_setreg(chip, reg, value) ((void)(value))
#define vdc_vram_stream(chip) ((void)0)
#define vdc_set_satb_address(chip, addr) assert((addr) == 0xff00)
static u16 vram[2][65536];
static unsigned wr[2], rd;
static void vdc_set_vram_write(int chip, unsigned addr) { wr[chip] = addr; }
static void vdc_set_vram_read(int chip, unsigned addr) { rd = addr; }
static u16 vdc_vram_get(int chip) { return vram[chip][rd++]; }
static void vdc_vram_put(int chip, u16 value)
{
    assert(wr[chip] < 65536);
    vram[chip][wr[chip]++] = value;
}

#include "kram_map.h"
#include "sat.h"

#include <stdio.h>
#include "entities.h"
static u8 level_start[0x54000];
static unsigned terrain_bytes, scenery_bytes;
static const u16 *colors, *sky, *scenery;
#define BINARY_LBA_LEVEL_BIN 0
static int load_bank(unsigned sector, u8 *dest, u8 *end)
{
    FILE *f = fopen("build/level.bin", "rb");
    assert(f && !sector);
    int ok = fread(dest, end-dest, 1, f);
    fclose(f);
    return ok;
}
static void bind_act(unsigned i) { assert(!i); }
#include "stage_bank.h"
static const u16 *table(int offset)
{
    return (const u16 *)(level_start + read32(level_start + read32(level_start)-ACT_BASE + offset)-ACT_BASE);
}
const u16 *act_metatiles(void) { return table(8); }
const u16 *act_grid(int layer) { return table(12+4*layer); }
static void put_run(unsigned a, int step, const u16 *data, int count) {}
#include "occlusion.h"

static void check_raise(void)
{
    sprite_begin();
    for (unsigned i = 0; i < 5; i++) {
        for (int j = 0; j < 4; j++) sprite_sat[VDC0][i][j] = i*4 + j;
        sprite_count[VDC0]++;
        if (i == 0) sprite_front = 1; // One HUD entry, then the player.
    }
    sprite_raise();
    static const u16 order[] = { 0, 4, 1, 2, 3 };
    for (int i = 0; i < 5; i++)
        for (int j = 0; j < 4; j++) assert(sprite_sat[VDC0][i][j] == order[i]*4 + j);
    assert(sprite_front == 2 && sprite_count[VDC0] == 5);
    sprite_begin();
    assert(!sprite_front);
}

static void check_occlusion(void)
{
    assert(ensure_act(0));
    terrain_update(0);
    update(7989, 1687);
    // Slot 8, Leaf Forest. Same coordinates with different OBJ priorities.
    sprite_begin();
    assert(sprite_queue(0, 109, 102, 0, 0x10));
    for (int i = 0; i < 7; i++)
        assert(sprite_queue(0, i == 6 ? 125 : 93 + i%3*16, 118 - i/3*16, 0, 0x8020));
    arena_begin(1020 - 2*22, 0);
    clip_sat(0, 0, 0, 0, 7989, 1687);
    assert(sprite_sat[0][0][0] == 166 && !sprite_sat[0][0][3]);
    for (int i = 1; i <= 7; i++) assert(!sprite_sat[0][i][0]);

    // A wide VDC1 spill can land in a VDC0 bank with an odd base.
    arena_begin(981, 0);
    sprite_begin();
    assert(sprite_queue(0, 21, 81, 0, 0x1120));
    clip_sat(0, 0, 0, 0, 7989, 1687);
    assert(sprite_sat[0][0][2] == 984*2);

    // Compare a flipped piece spanning the grassy edge with KING pixels.
    memset(vram[1], 255, 128);
    sprite_begin();
    assert(sprite_queue(1, 21, 81, 0, 0x8820));
    clip_sat(1, 0, 988, 16, 7989, 1687);
    assert(sprite_sat[1][0][2] == 1976);
    for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
        int wx = 8010+x, wy = 1768+y;
        unsigned tile = cell(act_grid(0), wx/8, wy/8) & 4095;
        unsigned word = terrain_lookup[4096 + tile*16 + wy%8*2 + wx%8/4];
        int visible = !(word >> (12 - wx%4*4) & 15);
        for (int p = 0; p < 4; p++)
            assert(((vram[1][988*64+p*16+15-y] >> x) & 1) == visible);
    }
}

// Cells a chip's entries put on one line.
static int cells_at(int chip, int line)
{
    int found = 0;
    for (unsigned i = 0; i < sprite_count[chip]; i++) {
        const u16 *entry = sprite_sat[chip][i];
        int y = entry[0] - 64;
        if (line >= y && line < y + (int)sat_height_cells(entry[3])*16) found += (int)sat_width_cells(entry[3]);
    }
    return found;
}

static void check_place(void)
{
    arena_forget();
    arena_begin(900, 0);
    // With room on VDC1 a piece stays whole.
    sprite_begin();
    place_object(40, 50, 64, 0x3100, 0);
    assert(sprite_count[VDC1] == 1 && !sprite_count[VDC0] && sprite_sat[VDC1][0][2] == 128);

    // VDC1 is full on the last 16 lines and VDC0 has one cell left on all.
    // Halves and quarters still show every line of a 32x64 piece.
    sprite_begin();
    for (int i = 0; i < 16; i++) assert(sprite_queue(VDC1, i*16, 98, 0, 0));
    for (int i = 0; i < 15; i++) for (int j = 0; j < 4; j++) assert(sprite_queue(VDC0, i*16, 50 + j*16, 0, 0));
    int before[2][240];
    for (int c = 0; c < 2; c++) for (int y = 0; y < 240; y++) before[c][y] = cells_at(c, y);
    place_object(40, 50, 64, 0x3100, 0);
    for (int y = 50; y < 98; y++)
        assert(cells_at(0, y) + cells_at(1, y) == before[0][y] + before[1][y] + 2);
    // One of the two cells fits below.
    assert(cells_at(0, 100) == 16 && cells_at(1, 100) == 16);
    for (int c = 0; c < 2; c++) for (int y = 0; y < 240; y++) {
        assert(cells_at(c, y) <= 16 && cells_at(c, y) == sprite_lines[c][y]);
    }

    // Halves of a flipped piece trade places.
    for (unsigned flip = 0; flip < 2; flip++) {
        sprite_begin();
        for (int i = 0; i < 15; i++) assert(sprite_queue(VDC1, i*16, 0, 0, 0) && sprite_queue(VDC0, i*16, 0, 0, 0));
        place_object(200, 0, 70, flip ? 0x0900 : 0x0100, 0);
        assert(sprite_count[VDC1] == 16 && sprite_count[VDC0] == 16);
        assert(sprite_sat[VDC1][15][1] == 232 && sprite_sat[VDC1][15][2] == (70 + flip)*2);
        assert(sprite_sat[VDC0][15][1] == 248 && !(sprite_sat[VDC0][15][3] & 0x100));
        int held, slot = arena_take(71 - flip, 1, &held);
        assert(held && sprite_sat[VDC0][15][2] == slot*2);
    }
}

// A piece that crosses the seam keeps only the lines of its own view.
static void check_seam(void)
{
    sprite_begin();
    view_end = 120;
    for (unsigned i = 0; i < 64; i++) vram[1][40*64 + i] = 0xffff;
    place_object(32, 110, 40, 5, 0);
    assert(sprite_count[1] == 1);
    clip_sat(1, 0, 980, 8, 0, 0);
    unsigned copy = sprite_sat[1][0][2] / 2;
    assert(copy >= 980 && copy < 988);
    for (unsigned i = 0; i < 64; i++) assert(vram[1][copy*64 + i] == (i % 16 < 10 ? 0xffff : 0));
    view_end = HEIGHT;
}

int main(void)
{
    check_seam();
    check_raise();
    check_place();
    arena_forget();
    check_occlusion();
    sprite_begin();
    for (int chip = 0; chip < 2; chip++) {
        for (int i = 0; i < 64; i++)
            assert(sprite_queue(chip, (i % 16)*16, (i / 16)*16, i, 3));
        assert(!sprite_queue(chip, 0, 100, 1, 0));
        sprite_commit_sat(chip);
        assert(vram[chip][65534] == 126);
    }
    sprite_begin();
    assert(!sprite_queue(VDC0, -16, 0, 0, 0));
    for (int i = 0; i < 8; i++) assert(sprite_queue(VDC1, i*32, -1, 4, 0x1100));
    assert(!sprite_queue(VDC1, 0, 30, 2, 0));
    assert(sprite_queue(VDC1, 0, 31, 2, 0));
    for (int i = 0; i < 1024; i++) vram[VDC1][i] = i;
    // Two banks of 10 from 1000. Repeats share a copy and blocks are aligned.
    arena_begin(1000, 0);
    spill_object(0, 0, 2, 0);
    spill_object(16, 0, 2, 0);
    spill_object(32, 0, 4, 0x1100);
    assert(!memcmp(vram[0] + 1009*64, vram[1] + 2*64, 128));
    assert(!memcmp(vram[0] + 1000*64, vram[1] + 4*64, 512));
    // Another block fits. The third does not.
    spill_object(64, 0, 8, 0x1100);
    spill_object(96, 0, 12, 0x1100);
    assert(sprite_count[0] == 4);
    assert(!memcmp(vram[0] + 1004*64, vram[1] + 8*64, 512));
    sprite_commit_sat(VDC0);
    assert(vram[0][0xff02] == 2018 && vram[0][0xff06] == 2018 && vram[0][0xff0a] == 2000);
    // The other bank has to be filled. The first one still holds everything.
    sprite_begin();
    arena_begin(1000, 1);
    unsigned before = wr[VDC0];
    spill_object(0, 0, 2, 0);
    assert(sprite_sat[0][0][2] == 1019*2 && wr[VDC0] != before);
    sprite_begin();
    arena_begin(1000, 0);
    before = wr[VDC0];
    spill_object(0, 0, 4, 0x1100);
    spill_object(32, 0, 2, 0);
    assert(sprite_sat[0][0][2] == 2000 && sprite_sat[0][1][2] == 2018 && wr[VDC0] == before);
    // A cached VDC1 slot may hold something else next time.
    spill_object(48, 0, VDC1_OBJECT_BASE + VDC1_FIXED_OBJECTS, 0);
    sprite_begin();
    arena_begin(1000, 0);
    before = wr[VDC0];
    spill_object(48, 0, VDC1_OBJECT_BASE + VDC1_FIXED_OBJECTS, 0);
    assert(wr[VDC0] != before);
    // Any other screen can overwrite it all.
    arena_forget();
    sprite_begin();
    arena_begin(1000, 0);
    assert(arena_take(2, 1, &(int){0}) == 1009 && arena_tags[0][0] == ARENA_NONE);
    sprite_begin();
    sprite_queue(VDC0, 0, 0, 1012, 0);
    sprite_queue(VDC0, 0, 0, 1016, 0);
    sprite_queue(VDC0, 0, 0, 1016, 0);
    sprite_commit_sat(VDC0);
    for (int i = 0xff0c; i < 65536; i++) assert(!vram[0][i]);
}
