#pragma once
#include "acts.h"
#include "memory.h"
#include "../../../include/platform/pcfx/act.h"
#include <string.h>

void *EwramMalloc(unsigned int size);

// Keep the act immutable across retries.
enum { MAX_RINGS = 800, MAX_SWITCHES = 200 };
static const unsigned char *streams[ACT_STREAM_COUNT];
static LOW_RAM unsigned short rings[MAX_RINGS*2];
static unsigned short ring_offset[MAX_RINGS];
static int ring_count, switch_count;

static unsigned read32(const unsigned char *p)
{
    return p[0] | p[1]<<8 | p[2]<<16 | (unsigned)p[3]<<24;
}

static int read_entities(const unsigned char *image, unsigned bytes)
{
    ring_count = switch_count = 0;
    if (bytes < 32) return 0;
    for (unsigned kind=0; kind<ACT_STREAM_COUNT; ++kind) {
        unsigned offset = read32(image+16+4*kind) - ACT_BASE;
        if ((offset & 3) || offset < 40 || offset > bytes-12) return 0;
        const unsigned char *data = image+offset;
        unsigned size = read32(data)>>8;
        if (size < 12 || size > bytes-offset) return 0;
        streams[kind] = data;
        unsigned width = read32(data+4), height = read32(data+8);
        if (width > 255 || height > 255 || 12+4*width*height > size) return 0;
        unsigned stride = kind == 3 ? 2 : kind == 2 ? 3 : 7;
        for (unsigned region=0; region<width*height; ++region) {
            unsigned start = read32(data+12+4*region);
            if (!start) continue;
            if (start < 8+4*width*height || start >= size-4) return 0;
            unsigned i = start+4;
            while (i<size && data[i]!=255) {
                if (size-i < stride) return 0;
                unsigned x = region%width*256 + data[i]*8;
                unsigned y = region/width*256 + data[i+1]*8;
                if (kind == 3) {
                    if (ring_count == MAX_RINGS) return 0;
                    if (i > 65535) return 0;
                    ring_offset[ring_count] = i;
                    rings[2*ring_count] = x;
                    rings[2*ring_count+1] = y;
                    ring_count++;
                } else if (kind == 0 && data[i+2] <= 1) {
                    if (switch_count == MAX_SWITCHES) return 0;
                    switch_count++;
                }
                i += stride;
            }
            if (i == size) return 0;
        }
    }
    return 1;
}

void PcfxRestoreStream(enum ActStream kind, void *dest)
{
    memcpy(dest, streams[kind], read32(streams[kind]) >> 8);
}

void *PcfxCreateStream(enum ActStream kind)
{
    void *dest = EwramMalloc(read32(streams[kind]) >> 8);
    if (dest) PcfxRestoreStream(kind, dest);
    return dest;
}
