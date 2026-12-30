#include <assert.h>
#include <string.h>
typedef unsigned short u16;
enum { VDC1 = 1 };
static unsigned address, writes;
static u16 vram[65536];
static void vdc_set_vram_write(int chip, unsigned addr) { assert(chip == VDC1); address = addr; }
static void vdc_vram_stream(int chip) { assert(chip == VDC1); }
static void vdc_vram_put(int chip, u16 value)
{
    assert(chip == VDC1 && address < 0xff00);
    vram[address++] = value;
    writes++;
}
#include "patterns.h"

int main(void)
{
    memset(slot_keys, 255, sizeof slot_keys);
    fixed_count = FIXED_OBJECTS;
    for (unsigned i=0; i<OBJECT_LIMIT-FIXED_OBJECTS; i++)
        for (int j=0; j<64; j++) overflow_tiles[i][j] = i*64+j;
    assert(visible_pattern(FIXED_OBJECTS-1,0) == FIXED_OBJECTS-1 && !writes);
    for (unsigned pass=0; pass<4; pass++) {
        slot_page = pass & 1;
        for (unsigned i=0; i<64; i++) {
            address = 0xff00+i*4;
            unsigned key = slot_page ? OBJECT_LIMIT-1-i : FIXED_OBJECTS+i;
            unsigned slot = visible_pattern(key,i);
            assert(slot == FIXED_OBJECTS+slot_page*64+i);
            assert(!memcmp(vram+slot*64, overflow_tiles[key-FIXED_OBJECTS],128));
            assert(address == 0xff00+i*4);
        }
    }
    assert(writes == 2*64*64);
    assert(visible_pattern(OBJECT_LIMIT-1,63) == VDC_PATTERNS-1);
    assert(writes == 2*64*64+64);
}
