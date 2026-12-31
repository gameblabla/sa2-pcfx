#pragma once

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

// A split view keeps its cells in half of the map's rows.
static int loaded_rows = ROWS, row_mask = 63, row_base;

// Which layers have covering tiles in a block of loaded cells.
static unsigned covered(int x, int y, int w, int h)
{
    int right = x + w, bottom = y + h;
    if (x < left) x = left;
    if (y < top) y = top;
    if (right > left + COLS) right = left + COLS;
    if (bottom > top + loaded_rows) bottom = top + loaded_rows;
    unsigned found = 0;
    for (; y < bottom; y++) {
        const unsigned char *row = world_cover + (row_base + (y & row_mask)) * 64;
        for (int i = x; i < right; i++) found |= row[i & 63];
    }
    return found;
}

static void cover_rows(u16 *rows, int layer, int x, int y)
{
    static const u8 open_air[8];
    int tx = x >> 3;
    for (int line = 0; line < 16;) {
        const u8 *part[3] = { open_air, open_air, open_air };
        int ty = (y + line) >> 3, found = 0;
        if (ty >= top && ty < top + loaded_rows) {
            unsigned row = (unsigned)(row_base + (ty & row_mask)) * 64;
            for (int i = 0; i < 3; i++) {
                unsigned at = row + (unsigned)((tx + i) & 63);
                if (tx + i < left || tx + i >= left + COLS || !(world_cover[at] >> layer & 1)) continue;
                part[i] = coverage(world_tiles[layer][at]);
                found = 1;
            }
        }
        if (!found) {
            line += 8 - ((y + line) & 7);
            continue;
        }
        const u8 *a = part[0], *b = part[1], *c = part[2];
        for (int r = (y + line) & 7; r < 8 && line < 16; r++, line++)
            rows[line] |= ((a[r] << 16) | (b[r] << 8) | c[r]) >> (8 - (x & 7));
    }
}

// VDC patterns are four planes of 16 rows. Only boundary crossings
// need a private copy. Never edit a shared pose or the preceding SAT's bank.
// VDC0 takes the copies from the arena, VDC1 from the slots at base.
static void clip_sat(int chip, unsigned first, unsigned base, unsigned room, int cx, int cy)
{
    unsigned used = 0;
    for (unsigned i = first; i < sprite_count[chip]; i++) {
        u16 *s = sprite_sat[chip][i];
        unsigned priority = (s[3] >> 4) & 3;
        s[3] &= ~0x30;
        int sy = (int)s[0] - 64;
        int seam = (view_first && sy < view_first)
            || (view_end < HEIGHT && sy + (int)sat_height_cells(s[3])*16 > view_end);
        if (priority < 2 && !seam) continue;
        int x = cx + (int)s[1] - 32, y = cy + (int)s[0] - 64;
        unsigned w = sat_width_cells(s[3]);
        unsigned h = sat_height_cells(s[3]);
        // Most sprites are in open air.
        unsigned layers = priority < 2 ? 0 : covered(x >> 3, y >> 3, (int)((x & 7) + w*16 + 7) >> 3, (int)((y & 7) + h*16 + 7) >> 3)
            & (priority == 3 ? 3 : 1);
        if (!layers && !seam) continue;
        unsigned count = w * h;
        unsigned flip = (s[3] >> 11 & 1) | (s[3] >> 14 & 2);
        u16 masks[8][16];
        memset(masks, 0, count * sizeof masks[0]);
        unsigned any = 0, all = 65535;
        for (unsigned j = 0; j < count; j++) {
            int dx = x + (int)(j % w) * 16, dy = y + (int)(j / w) * 16;
            if (layers & 1) cover_rows(masks[j], 0, dx, dy);
            if (layers & 2) cover_rows(masks[j], 1, dx, dy);
            if (seam)
                for (int r = 0, line = sy + (int)(j / w) * 16; r < 16; r++, line++)
                    if (line < view_first || line >= view_end) masks[j][r] = 65535;
            for (int r = 0; r < 16; r++) {
                any |= masks[j][r];
                all &= masks[j][r];
            }
        }
        if (!any) continue;
        if (all == 65535) {
            s[0] = 0;
            continue;
        }
        int slot, held;
        if (chip == VDC0) slot = arena_take(ARENA_NONE, count, &held);
        else {
            unsigned next = (base + used + count - 1) & ~(count - 1);
            slot = next + count > base + room ? -1 : (int)next;
            if (slot >= 0) used = next + count - base;
        }
        if (slot < 0) {
            DROP(DROP_CLIP);
            s[0] = 0;
            continue;
        }
        for (unsigned j = 0; j < count; j++) {
            u16 keep[16];
            unsigned jx = (flip & 1) ? (w - 1 - (j % w)) : (j % w);
            unsigned jy = (flip & 2) ? (h - 1 - (j / w)) : (j / w);
            const u16 *mask = masks[jy * w + jx];
            for (int r = 0; r < 16; r++) {
                unsigned v = mask[flip & 2 ? 15-r : r];
                keep[r] = ~(flip & 1 ? reverse_row(v) : v);
            }
            vdc_set_vram_read(chip, (s[2]/2 + j)*64);
            vdc_vram_stream(chip);
            vdc_set_vram_write(chip, ((unsigned)slot + j)*64);
            vdc_vram_stream(chip);
            // The data port keeps separate read and write addresses.
            for (int plane = 0; plane < 4; plane++) {
                for (const u16 *k = keep; k < keep + 16; k += 4) {
                    vdc_vram_put(chip, vdc_vram_get(chip) & k[0]);
                    vdc_vram_put(chip, vdc_vram_get(chip) & k[1]);
                    vdc_vram_put(chip, vdc_vram_get(chip) & k[2]);
                    vdc_vram_put(chip, vdc_vram_get(chip) & k[3]);
                }
            }
        }
        s[2] = (unsigned)slot*2;
    }
}
