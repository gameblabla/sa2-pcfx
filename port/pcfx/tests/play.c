#include <stdio.h>
#include <string.h>
#include <assert.h>
#include "play.h"

static void put(unsigned address, unsigned value) { (void)address; (void)value; }

void EwramInitHeap(void);
void EwramFree(void *);

int main(void)
{
    FILE *file = fopen("build/level.bin", "rb");
    static unsigned char image[0x58000];
    assert(file);
    EwramInitHeap();
    for (int i=sizeof acts/sizeof acts[0]-1; i>=0; --i) {
        assert(!fseek(file, acts[i].sector*2048, SEEK_SET));
        assert(acts[i].bytes <= sizeof image);
        assert(fread(image, 1, acts[i].bytes, file) == acts[i].bytes);

        assert(read_entities(image, acts[i].bytes));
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
    Player p;
    Controls c = {0};
    restart(&p);
    assert(!leaf_solid(1,96,671,0) && leaf_solid(1,96,672,0));
    assert(!leaf_solid(0,96,672,0));
    assert(layer_at(1,3361,744)==0);
    assert(layer_at(0,3328,744)==1);
    assert(layer_at(0,96,655)==0);
    for (int i=0; i<200; i++) {
        read_controls(&c, i<60 ? JOY_RIGHT : i>=70 && i<90 ? JOY_I : 0);
        simulate(&p, &c);
        if (i==90) assert(!p.grounded && p.feet/Q<600);
    }
    assert(p.grounded && p.x/Q==768 && p.feet/Q==688 && p.count==1);
    read_controls(&c,JOY_RUN | JOY_LEFT);
    simulate(&p,&c);
    assert(c.paused && p.ticks==200 && p.vx==0);
    read_controls(&c,0);
    read_controls(&c,JOY_RUN | JOY_III);
    simulate(&p,&c);
    assert(!c.paused && p.x/Q==96 && p.count==0);
    for (int i=0; i<ring_count; i++) assert(!p.taken[i]);
    pan(&c,MAX_X,MAX_Y);
    update(c.x,c.y);
}
