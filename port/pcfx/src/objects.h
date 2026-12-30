#pragma once
#include "../build/actors.h"

#ifndef BINARY_LBA_ACTORS_BIN
#define BINARY_LBA_ACTORS_BIN 0
#endif

typedef struct {
    unsigned key;
    u16 first;
    u8 count, palette, width, height;
    u16 reserved;
} ObjectFrame;

typedef struct {
    u16 pattern;
    u8 x, y;
} ObjectPiece;

static const ObjectFrame *object_frames;
static const ObjectPiece *object_pieces;
static const u16 *object_colors;
static unsigned frame_count;
enum { FIXED_PALETTES = sizeof actor_colors / (16 * sizeof(u16)) };
static u8 active_palettes[16 - FIXED_PALETTES];

#include "patterns.h"

// Borrow the act window only before switching levels. The first 8 KiB of
// the screen buffer holds the cloud map, followed by 16 KiB for objects and 24 KiB for player poses.
static int load_objects(unsigned index)
{
    if (index >= PLAYABLE_ACTS) return 0;
    unsigned bytes = actors[index].bytes;
    if (bytes < 2048 || bytes > 0x54000 || (bytes & 2047)) return 0;
    if (eris_cd_read(BINARY_LBA_ACTORS_BIN + actors[index].sector, level_start, bytes) != bytes) return 0;
    unsigned frames = read32(level_start), pieces = read32(level_start+4);
    unsigned palettes = read32(level_start+8), patterns = read32(level_start+12);
    if (frames > 2048 || pieces > 8192 || palettes > 32 || patterns > OBJECT_LIMIT) return 0;
    unsigned desc = 16 + frames*sizeof(ObjectFrame) + pieces*sizeof(ObjectPiece) + palettes*32;
    if (desc > 16384 || desc + patterns*128 > bytes) return 0;
    u8 *dir = screen_bank+8192;
    memcpy(dir, level_start, desc);
    frame_count = frames;
    object_frames = (const ObjectFrame *)(dir+16);
    object_pieces = (const ObjectPiece *)(object_frames+frames);
    object_colors = (const u16 *)(object_pieces+pieces);
    for (unsigned i=0; i<frames; i++) {
        const ObjectFrame *f = object_frames+i;
        if (f->first+f->count > pieces || f->palette >= palettes) return 0;
        if (i && f->key <= object_frames[i-1].key) return 0;
    }
    for (unsigned i=0; i<pieces; i++)
        if ((object_pieces[i].pattern & ~0x800u) >= patterns) return 0;
    memset(active_palettes, 255, sizeof active_palettes);
    vdc_set_vram_write(VDC1, 0);
    vdc_vram_stream(VDC1);
    const u16 *tiles = (const u16 *)(level_start+desc);
    fixed_count = patterns <= VDC_PATTERNS ? patterns : FIXED_OBJECTS;
    if (patterns > fixed_count)
        memcpy(overflow_tiles,tiles+fixed_count*64,(patterns-fixed_count)*128);
    memset(slot_keys,255,sizeof slot_keys);
    for (unsigned i=0; i<fixed_count*64; i++) vdc_vram_put(VDC1,tiles[i]);
    return 1;
}

static const ObjectFrame *object_frame(unsigned key)
{
    unsigned lo = 0, hi = frame_count;
    while (lo < hi) {
        unsigned mid = (lo+hi)/2;
        if (object_frames[mid].key < key) lo = mid+1;
        else hi = mid;
    }
    return lo < frame_count && object_frames[lo].key == key ? object_frames+lo : NULL;
}

static void draw_objects(const StageView *view, int camera)
{
    const u16 *entry = view->oam;
    int n = 0;
    slot_page ^= 1;
    u8 palettes[32];
    unsigned used = 0;
    memset(palettes, 255, sizeof palettes);
    vdc_set_vram_write(VDC1, 0xff00);
    vdc_vram_stream(VDC1);
    for (int i=0; !camera && i<128 && n<64; i++, entry+=6) {
        int x = (short)entry[0], y = (short)entry[1];
        if (x>=WIDTH || y>=HEIGHT || (entry[2]&3)==2) continue;
        unsigned key = view->keys[entry[4]&1023];
        const ObjectFrame *f = object_frame(key);
        if (!f || x+f->width<=0 || y+f->height<=0) continue;
        unsigned pal = f->palette;
        if (palettes[pal]==255) {
            if (used == sizeof active_palettes) continue;
            if (active_palettes[used] != pal) {
                for (int j=0; j<16; j++) tetsu_set_palette(256+(FIXED_PALETTES+used)*16+j, object_colors[pal*16+j]);
                active_palettes[used] = pal;
            }
            palettes[pal] = FIXED_PALETTES+used++;
        }
        unsigned flip = entry[2]&1 ? 0 : (entry[2]>>11)&3;
        for (int j=0; j<f->count && n<64; j++) {
            const ObjectPiece *p = object_pieces+f->first+j;
            int sx = x + (flip&1 ? f->width-16-p->x : p->x);
            int sy = y + (flip&2 ? f->height-16-p->y : p->y);
            if (sx<=-16 || sy<=-16 || sx>=WIDTH || sy>=HEIGHT) continue;
            unsigned pattern = visible_pattern(p->pattern & 0x7ff,n);
            vdc_vram_put(VDC1,sy+64);
            vdc_vram_put(VDC1,sx+32);
            vdc_vram_put(VDC1,pattern*2);
            vdc_vram_put(VDC1,palettes[pal] | (((flip&1)<<11) ^ (p->pattern & 0x800)) | ((flip&2)<<14));
            n++;
        }
    }
    while (n++<64) for (int j=0; j<4; j++) vdc_vram_put(VDC1,0);
    vdc_set_satb_address(VDC1,0xff00);
    vdc_setreg(VDC1,VDC_REG_CR,VDC_CR_SB);
    vdc_setreg(VDC1,VDC_REG_DCR,VDC_DCR_SATB_AUTO);
}
