#include <assert.h>
#include <string.h>

typedef unsigned short u16;
typedef unsigned char u8;
enum { WIDTH = 256, HEIGHT = 240 };
#define VDC0 0
#define VDC1 1
#define vdc_setreg(chip, reg, value) ((void)0)
#define vdc_vram_stream(chip) ((void)0)
#define vdc_set_satb_address(chip, addr) assert((addr) == 0xff00)
static u16 vram[2][65536];
static unsigned wr[2], rd;
static void vdc_set_vram_write(int chip, unsigned addr) { wr[chip] = addr; }
static void vdc_set_vram_read(int chip, unsigned addr) { assert(chip == VDC1); rd = addr; }
static u16 vdc_vram_read(int chip) { return vram[chip][rd++]; }
static void vdc_vram_put(int chip, u16 value)
{
    assert(wr[chip] < 65536);
    vram[chip][wr[chip]++] = value;
}

#include "sat.h"

int main(void)
{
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
    spill_base = 1012;
    spill_object(0, 0, 2, 0);
    spill_object(16, 0, 2, 0);
    assert(spill_used == 1);
    spill_object(32, 0, 4, 0x1100);
    assert(spill_used == 8);
    assert(!memcmp(vram[0] + 1016*64, vram[1] + 4*64, 512));
    spill_object(64, 0, 10, 0);
    assert(sprite_count[0] == 3);
    sprite_commit_sat(VDC0);
    assert(vram[0][0xff02] == 2024 && vram[0][0xff0a] == 2032);
    for (int i = 0xff0c; i < 65536; i++) assert(!vram[0][i]);
}
