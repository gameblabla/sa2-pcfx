#include <assert.h>
#include <stdio.h>
#include "entities.h"

static int map_width, map_height;
static const unsigned short *terrain_lookup;
typedef unsigned short u16;
static unsigned char level_start[0x54000];
static unsigned terrain_bytes, scenery_bytes, reads, bound;
static const u16 *colors, *sky, *scenery;
static FILE *archive;
static int fail_read;
#define BINARY_LBA_LEVEL_BIN 0
static int load_bank(unsigned sector, unsigned char *dest, unsigned char *end)
{
    unsigned bytes = end - dest;
    reads++;
    assert(bytes <= sizeof level_start);
    assert(!fseek(archive, sector*2048, SEEK_SET));
    return fread(dest, 1, fail_read ? 2048 : bytes, archive) == bytes;
}
static void bind_act(unsigned index) { bound = index; }
#include "stage_bank.h"

static void check_residency(void)
{
    for (unsigned level = 0; level < 34; ++level) {
        unsigned before = reads;
        if (level > 29 || level % 4 == 3) {
            assert(!ensure_act(level) && reads == before);
            continue;
        }
        assert(ensure_act(level) && reads == before+1);
        terrain_frame = 0;
        assert(!terrain_update(0));
        if (animation[2]) {
            assert(!terrain_update(animation[3]-1));
            for (unsigned f = 1; f < animation[2]; f++) {
                assert(terrain_update(f*animation[3]) == animation+4+(f-1)*animation[1]/2);
                assert(!terrain_update(f*animation[3]));
            }
            assert(terrain_update(animation[2]*animation[3]) == terrain_lookup+4096+animation[0]*16);
        }
        assert(bound == level - level/4);
        assert(ensure_act(level) && reads == before+1);
    }
    assert(reads == 23);
    fail_read = 1;
    assert(!ensure_act(0));
    fail_read = 0;
    assert(ensure_act(29) && reads == 25);
}

int main(void)
{
    archive = fopen("build/level.bin", "rb");
    assert(archive);
    check_residency();
    fclose(archive);
    return 0;
}
