#pragma once

// Open air is tile 0, whose mask is empty unless an animation starts there.
static int blank_tile;

// KING and both VDCs share one OBJ priority. Keep that above the HUD's
// backdrop and remove only the pixels hidden by higher-priority terrain.
static const u8 *coverage(unsigned tile)
{
    if (terrain_frame && tile >= animation[0])
        tile += terrain_frame * (animation[1] / 32);
    return mask_rows + mask_offsets[tile];
}

static unsigned reverse_row(unsigned v)
{
    v = ((v & 0x5555) << 1) | ((v >> 1) & 0x5555);
    v = ((v & 0x3333) << 2) | ((v >> 2) & 0x3333);
    v = ((v & 0x0f0f) << 4) | ((v >> 4) & 0x0f0f);
    return (v << 8) | (v >> 8);
}

static void cover_rows(u16 *rows, const u16 *grid, int x, int y)
{
    int tx = x >> 3;
    for (int line = 0; line < 16;) {
        unsigned tiles[3];
        cells(grid, tx, (y + line) >> 3, 3, tiles);
        if (!(tiles[0] | tiles[1] | tiles[2]) && blank_tile) {
            line += 8 - ((y + line) & 7);
            continue;
        }
        const u8 *a = coverage(tiles[0]), *b = coverage(tiles[1]), *c = coverage(tiles[2]);
        for (int r = (y + line) & 7; r < 8 && line < 16; r++, line++)
            rows[line] |= ((a[r] << 16) | (b[r] << 8) | c[r]) >> (8 - (x & 7));
    }
}

// VDC patterns are four planes of 16 rows. Only boundary crossings
// need a private copy. Never edit a shared pose or the preceding SAT's bank.
static void clip_sat(int chip, unsigned base, unsigned room, int cx, int cy)
{
    unsigned used = 0, solid = 0;
    const u8 *air = coverage(0);
    for (int r = 0; r < 8; r++) solid |= air[r];
    blank_tile = !solid;
    const u16 *front = Map_zone_1_act_1_fg0, *back = Map_zone_1_act_1_fg1;
    for (unsigned i = 0; i < sprite_count[chip]; i++) {
        u16 *s = sprite_sat[chip][i];
        unsigned priority = (s[3] >> 4) & 3;
        s[3] &= ~0x30;
        if (priority < 2) continue;
        int x = cx + (int)s[1] - 32, y = cy + (int)s[0] - 64;
        unsigned w = sat_width_cells(s[3]);
        unsigned h = sat_height_cells(s[3]);
        unsigned count = w * h;
        unsigned flip = (s[3] >> 11 & 1) | (s[3] >> 14 & 2);
        u16 masks[8][16];
        memset(masks, 0, count * sizeof masks[0]);
        unsigned any = 0, all = 65535;
        for (unsigned j = 0; j < count; j++) {
            int dx = x + (int)(j % w) * 16, dy = y + (int)(j / w) * 16;
            cover_rows(masks[j], front, dx, dy);
            if (priority == 3) cover_rows(masks[j], back, dx, dy);
            for (int r = 0; r < 16; r++) {
                any |= masks[j][r];
                all &= masks[j][r];
            }
        }
        if (!any) continue;
        unsigned slot = ((base + used + count - 1) & ~(count - 1)) - base;
        if (all == 65535 || slot + count > room) {
            if (all != 65535) DROP(DROP_CLIP);
            s[0] = 0;
            continue;
        }
        used = slot + count;
        for (unsigned j = 0; j < count; j++) {
            u16 data[64], keep[16];
            unsigned jx = (flip & 1) ? (w - 1 - (j % w)) : (j % w);
            unsigned jy = (flip & 2) ? (h - 1 - (j / w)) : (j / w);
            const u16 *mask = masks[jy * w + jx];
            for (int r = 0; r < 16; r++) {
                unsigned v = mask[flip & 2 ? 15-r : r];
                keep[r] = ~(flip & 1 ? reverse_row(v) : v);
            }
            vdc_set_vram_read(chip, (s[2]/2 + j)*64);
            for (int k = 0; k < 64; k++) data[k] = vdc_vram_read(chip) & keep[k & 15];
            vdc_set_vram_write(chip, (base + slot + j)*64);
            vdc_vram_stream(chip);
            for (int k = 0; k < 64; k++) vdc_vram_put(chip, data[k]);
        }
        s[2] = (base + slot)*2;
    }
}
