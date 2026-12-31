#include <stdio.h>
#include <string.h>
#include <assert.h>
#include "entities.h"
void act_spawn(int *, int *);
int leaf_solid(int, int, int, int);


void EwramInitHeap(void);
void EwramFree(void *);

int main(void)
{
    FILE *file = fopen("build/level.bin", "rb");
    static unsigned char image[0x54000];
    assert(file);
    EwramInitHeap();
    for (int i=sizeof acts/sizeof acts[0]-1; i>=0; --i) {
        assert(!fseek(file, acts[i].sector*2048, SEEK_SET));
        assert(acts[i].bytes <= sizeof image);
        assert(fread(image, 1, acts[i].bytes, file) == acts[i].bytes);

        assert(read_entities(image, acts[i].bytes));
        if (i == 24) {
            // The ring hunt's lists come from the Single Pak program.
            assert(ring_count == 110);
            continue;
        }
        void *copies[ACT_STREAM_COUNT];
        const char *names[] = {"interactables", "enemies", "itemboxes", "rings"};
        const char *slots[] = {"1", "2", "boss", "xx", "ta53", "unused"};
        for (int k=0; k<4; ++k) {
            char path[128], zone[8];
            if (i<21) snprintf(zone, sizeof zone, "%d", i/3+1);
            else strcpy(zone, "final");
            snprintf(path, sizeof path, "../../data/sa2/maps/zone_%s/act_%s/entities/%s.bin",
                     zone, slots[i%3 + (i>=21 ? 3 : 0)], names[k]);
            FILE *raw = fopen(path, "rb");
            assert(raw);
            unsigned char expected[16384];
            size_t length = fread(expected, 1, sizeof expected, raw);
            assert(fgetc(raw) == EOF && !ferror(raw));
            fclose(raw);
            assert(length == read32(streams[k])>>8);
            assert(!memcmp(expected, streams[k], length));
            copies[k] = PcfxCreateStream(k);
            assert(copies[k] && !memcmp(copies[k], expected, length));
            memset(copies[k], 255, length);
            PcfxRestoreStream(k, copies[k]);
            assert(!memcmp(copies[k], expected, length));
        }
        for (int k = 0; k < ACT_STREAM_COUNT; k++) EwramFree(copies[k]);
    }
    fclose(file);
    assert(switch_count == 97 && ring_count == 291);
    int x, y;
    act_spawn(&x, &y);
    assert(x == 96 && y == 655);
    assert(!leaf_solid(1,96,671,0) && leaf_solid(1,96,672,0));
    assert(!leaf_solid(0,96,672,0));
}
