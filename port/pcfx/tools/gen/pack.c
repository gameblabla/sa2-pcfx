/* The playable characters' banks and the act graphics header. */
#include "gen.h"

static const struct { const char *name; int lo, hi, rot[3], steps, clo, chi; } CHARACTERS[] = {
    {"sonic",      0,  91, {9, 55, 75},     7, 0, 0},
    {"cream",     91, 182, {100, 146, 166}, 3, 455, 471},
    {"tails",    182, 273, {191, 237, 257}, 3, 0, 0},
    {"knuckles", 273, 364, {282, 328, 348}, 7, 0, 0},
    {"amy",      364, 455, {373, 419, 439}, 7, 0, 0},
};
/* The spin animation holds the ball, then Tails' tails or Cream's ears. SA2
 * turns those about the ball to trail behind it. */
#define LIMB_ANIM 4
#define LIMB_FIRST 4

/* Poses that no two-player mode shows: cutscenes, and the special stage's view
 * from behind. Those of Music Plant's springs, notes and flutes only show there. */
static int story_anim(int a) { return a == 34 || a == 35 || (a >= 36 && a < 48) || (a >= 85 && a < 91); }
static int music_anim(int a) { return a >= 65 && a <= 67; }

static void hflip(const u8 *p, u8 *o) {
    for (int i = 0; i < 128; i++) {
        int v = p[i ^ 1], r = 0;
        for (int b = 0; b < 8; b++) r |= (v >> b & 1) << (7 - b);
        o[i] = r;
    }
}
static void vflip(const u8 *p, u8 *o) {
    for (int plane = 0; plane < 4; plane++)
        for (int r = 0; r < 16; r++) memcpy(o + plane*32 + r*2, p + plane*32 + (15 - r)*2, 2);
}
/* Bits 13/14 mark H-flip/V-flip relative to the stored dictionary tile. */
static int add_piece(Map *d, const u8 *piece) {
    u8 h[128], v[128], hv[128];
    int i = map_find(d, piece, 128);
    if (i >= 0) return i;
    hflip(piece, h);
    if ((i = map_find(d, h, 128)) >= 0) return i | 0x2000;
    vflip(piece, v);
    if ((i = map_find(d, v, 128)) >= 0) return i | 0x4000;
    vflip(h, hv);
    if ((i = map_find(d, hv, 128)) >= 0) return i | 0x6000;
    check(d->n < 8192);
    return map_add(d, piece, 128, 0);
}

static void rotate_nearest(const u8 *buf, int w, int h, double angle, u8 *o) {
    double rad = angle * (3.14159265358979323846 / 180.0), ca = m_cos(rad), sa = m_sin(rad);
    double cx = w / 2.0, cy = h / 2.0;
    for (int y = 0; y < h; y++) {
        double dy = y - cy;
        for (int x = 0; x < w; x++) {
            double dx = x - cx;
            int sx = (int)m_round(ca * dx + sa * dy + cx), sy = (int)m_round(-sa * dx + ca * dy + cy);
            o[y*w + x] = sx >= 0 && sx < w && sy >= 0 && sy < h ? buf[sy*w + sx] : 0;
        }
    }
}

typedef struct { Buf blob; int meta[11], comp_slots, race_ends[4]; } Packed;

static void add_pose(const u8 *cells, int w, int h, Map *dict, Ints *pieces) {
    const Piece *p;
    int n = tile_frame(cells, w, h, 0, &p);
    for (int i = 0; i < n; i++) {
        int dx = p[i].x - w/2, dy = p[i].y - h;
        push(pieces, add_piece(dict, p[i].cells));
        push(pieces, (dx + 128) | ((dy + 128) << 8));
    }
}

static int by_rank(i32 a, i32 b, void *ctx) { return ((int *)ctx)[a] - ((int *)ctx)[b]; }

static Packed pack_character(int c, const Objects *o, int fixed, int hud_pats) {
    const char *name = CHARACTERS[c].name;
    int lo = CHARACTERS[c].lo, hi = CHARACTERS[c].hi, steps = CHARACTERS[c].steps;
    Map dict = {0};
    Ints pieces = {0}, frames = {0}, rot_src = {0}, rot_dir = {0}, spin = {0};
    const Record **recs = alloc(o->n * sizeof *recs);
    int nrecs = 0;
    for (int i = 0; i < o->n; i++)
        if (o->r[i].anim >= lo && o->r[i].anim < hi) recs[nrecs++] = &o->r[i];
    int key_base = recs[0]->key;
    for (int i = 0; i < nrecs; i++)
        if (recs[i]->anim == lo + LIMB_ANIM) push(&spin, recs[i]->key);
    int limbs[65536 / 64] = {0}, nlimbs = 0;
    int owner = c == 1 || c == 2; /* Cream and Tails */
    if (owner)
        for (int i = LIMB_FIRST; i < spin.n; i++) limbs[nlimbs++] = spin.v[i] - key_base;
    check(!nlimbs || nlimbs == 8);
    u8 *is_limb = alloc(65536);
    for (int i = 0; i < nlimbs; i++) is_limb[limbs[i]] = 1;
    for (int i = 0; i < nrecs; i++) {
        const Record *r = recs[i];
        int rel = r->key - key_base;
        check(rel >= 0 && rel < 65534);
        push(&frames, rel), push(&frames, pieces.n);
        add_pose(o->archive + r->off + 32, r->w, r->h, &dict, &pieces);
        const int *rot = CHARACTERS[c].rot;
        if (r->anim == rot[0] || r->anim == rot[1] || r->anim == rot[2] || is_limb[rel]) push(&rot_src, i);
    }
    int base_count = frames.n / 2;
    double deg_step = 180.0 / (steps + 1);
    for (int s = 0; s < rot_src.n; s++) {
        const Record *r = recs[rot_src.v[s]];
        int w = r->w, h = r->h, pw = (w + 15) / 16 * 16;
        /* The stored cells, cut down to the frame's size. */
        u8 *cells = cell_pixels(o->archive + r->off + 32, w, h), *buf = alloc(w * h), *turned = alloc(w * h);
        for (int y = 0; y < h; y++) memcpy(buf + y*w, cells + y*pw, w);
        push(&rot_dir, r->key - key_base);
        for (int step = 1; step <= steps; step++) {
            push(&rot_dir, frames.n / 2);
            push(&frames, 65534), push(&frames, pieces.n);
            rotate_nearest(buf, w, h, step * deg_step, turned);
            Cell *cut;
            int n = encode_vdc_pieces(turned, w, h, 1, &cut);
            u8 *joined = alloc(n * 128);
            for (int i = 0; i < n; i++) memcpy(joined + 128*i, cut[i].data, 128);
            add_pose(joined, w, h, &dict, &pieces);
        }
    }
    int comp_first = frames.n / 2, comp_count = 0, comp_key_base = 0, comp_slots = 0;
    if (CHARACTERS[c].chi)
        for (int i = 0; i < o->n; i++) {
            const Record *r = &o->r[i];
            if (r->anim < CHARACTERS[c].clo || r->anim >= CHARACTERS[c].chi) continue;
            if (!comp_count) comp_key_base = r->key;
            int rel = r->key - comp_key_base, start = pieces.n;
            check(rel >= 0 && rel < 65534);
            push(&frames, rel), push(&frames, start);
            add_pose(o->archive + r->off + 32, r->w, r->h, &dict, &pieces);
            comp_slots = imax(comp_slots, (pieces.n - start) / 2);
            comp_count++;
        }
    push(&frames, 65535), push(&frames, pieces.n);
    /* Two racers share the memory of one story player. Sort the bank by how much
     * they need a pose, so that each reads as long a prefix as fits: first the
     * runs and the ball, which stay on the VDC, then the other poses and the
     * quarter turns, Music Plant's, the 45 degree turns and the finer ones. */
    int nframes = frames.n / 2;
    int *ranks = alloc(nframes * sizeof *ranks);
    for (int i = 0; i < nframes; i++) ranks[i] = -1;
    for (int i = 0; i < nrecs; i++) {
        int a = recs[i]->anim - lo;
        ranks[i] = story_anim(a) ? 5 : music_anim(a) ? 2 : a == 9 || a == 10 ? 0 : 1;
    }
    int half = steps + 1;
    for (int i = 0; i < rot_dir.n; i++) {
        int step = i % half;
        if (step) {
            int limb = is_limb[rot_dir.v[i - step]];
            ranks[rot_dir.v[i]] = limb || step*2 == half ? 1 : step*4 % half == 0 ? 3 : 4;
        }
    }
    for (int f = comp_first; f < comp_first + comp_count; f++) ranks[f] = 1;
    int *rank = alloc(dict.n * sizeof *rank), *remap = alloc(dict.n * sizeof *remap);
    i32 *order = alloc(dict.n * sizeof *order);
    for (int i = 0; i < dict.n; i++) rank[i] = 5, order[i] = i;
    for (int f = 0; f < nframes; f++) {
        if (ranks[f] < 0) continue;
        for (int j = frames.v[2*f+1]; j < frames.v[2*f+3]; j += 2) {
            int p = pieces.v[j] & 0x1fff;
            rank[p] = imin(rank[p], ranks[f]);
        }
    }
    sort(order, dict.n, by_rank, rank);
    for (int i = 0; i < dict.n; i++) remap[order[i]] = i;
    for (int j = 0; j < pieces.n; j += 2) pieces.v[j] = (pieces.v[j] & 0xe000) | remap[pieces.v[j] & 0x1fff];
    Buf bank = {0}, directory = {0};
    for (int i = 0; i < dict.n; i++) put(&bank, dict.e[order[i]].key, 128);
    Packed r = {0};
    for (int last = 1; last <= 4; last++)
        for (int i = 0; i < dict.n; i++) r.race_ends[last-1] += rank[i] <= last;
    align(&bank, 2048);
    int body_end = comp_first * 2 + 2, slots = 0;
    for (int a = 1, b = 3; b < body_end; a += 2, b += 2) slots = imax(slots, (frames.v[b] - frames.v[a]) / 2);
    check(hud_pats + fixed + 2*slots + 2*comp_slots <= 1020);
    check(bank.n > (size_t)fixed*128 && bank.n - fixed*128 <= 512*1024);
    for (int i = 0; i < frames.n; i++) put16(&directory, frames.v[i]);
    for (int i = 0; i < pieces.n; i++) put16(&directory, pieces.v[i]);
    for (int i = 0; i < rot_dir.n; i++) put16(&directory, rot_dir.v[i]);
    align(&directory, 2048);
    check(directory.n <= 40*1024);
    int total = frames.n / 2 - 1;
    int meta[11] = { directory.n / 2048, total, fixed, slots, base_count, rot_src.n, steps, key_base,
                     comp_key_base, comp_first, comp_count };
    memcpy(r.meta, meta, sizeof meta);
    r.comp_slots = comp_slots;
    put(&r.blob, directory.p, directory.n);
    put(&r.blob, bank.p, bank.n);
    say("player %s: %u sectors, %d frames, slots=%d, rot_steps=%d, comp=%d (comp_slots=%d)",
        name, (unsigned)(r.blob.n / 2048), total, slots, steps, comp_count, comp_slots);
    return r;
}

/* The digits and the colon as VDC background tiles, after an empty one.
 *
 * A digit is a column of two tiles, once for the top line of the HUD and once
 * for the score. The score starts 14 lines down, so its two are drawn 2 lines
 * higher in the cell below. Colons sit one pixel right of their cell. */
static void hud_font(const Objects *o, const Record *digits, int n, Ints *tiles) {
    for (int i = 0; i < 16; i++) push(tiles, 0);
    for (int i = 0; i < n; i++) {
        check(digits[i].w == 8 && digits[i].h == 16 && digits[i].size == 128);
        u8 *cell = cell_pixels(o->archive + digits[i].off + 32, 8, 16), glyph[16][8];
        for (int y = 0; y < 16; y++) memcpy(glyph[y], cell + y*16, 8);
        if (i == 10)
            for (int y = 0; y < 16; y++) {
                check(!glyph[y][0]);
                memmove(glyph[y], glyph[y] + 1, 7);
                glyph[y][7] = 0;
            }
        for (int x = 0; x < 8; x++) check(!glyph[0][x] && !glyph[1][x]);
        for (int shift = 0; shift < 4; shift += 2) {
            int rows[16][4];
            for (int y = 0; y < 16; y++)
                for (int p = 0; p < 4; p++) {
                    int v = 0;
                    for (int x = 0; x < 8; x++) v |= (glyph[(y + shift) % 16][x] >> p & 1) << (7 - x);
                    rows[y][p] = v;
                }
            for (int t = 0; t < 16; t += 8) {
                for (int y = t; y < t + 8; y++) push(tiles, rows[y][0] | rows[y][1] << 8);
                for (int y = t; y < t + 8; y++) push(tiles, rows[y][2] | rows[y][3] << 8);
            }
        }
    }
    /* The white line between the two views of a local match. It straddles two
     * cells, a pixel in each. Color 1 is white, as in the digits. */
    for (int line = 7; line >= 0; line -= 7) {
        for (int y = 0; y < 8; y++) push(tiles, y == line ? 0xff : 0);
        for (int y = 0; y < 8; y++) push(tiles, 0);
    }
    /* KING has no mosaic. Blocks of three densities cover the view instead. */
    static const int cells[3][2] = { {9, 0}, {9, 6}, {15, 6} };
    for (int c = 0; c < 3; c++) {
        for (int y = 0; y < 8; y++) push(tiles, 0);
        for (int y = 0; y < 8; y++) {
            int bits = cells[c][y / 4], shift = (y / 2 % 2) * 2;
            push(tiles, ((bits & 1 << shift ? 0xf0 : 0) | (bits & 2 << shift ? 0x0f : 0)) << 8);
        }
    }
}

static void words(Ints *a, const u8 *p, int bytes) { for (int i = 0; i < bytes; i += 2) push(a, get16(p + i)); }

typedef struct { const char *name; Ints v; } Array;

/* Returns how many arrays of the header it filled. */
static int sprites(Array *d) {
    Objects o = objects_load();
    Ints patterns = {0}, palettes = {0};
    Map banks = {0};
    const Record *rings[4096], *cheese = 0;
    for (int anim = 0; anim <= 726; anim += 726) {
        int n = 0;
        for (int i = 0; i < o.n; i++)
            if (o.r[i].anim == anim) rings[n++] = &o.r[i];
        const u8 *pal = o.archive + rings[0]->off;
        map_add(&banks, pal, 32, palettes.n / 16);
        words(&palettes, pal, 32);
        if (anim == 726)
            for (int i = 0; i < 4; i++) {
                check(rings[i]->size == 128);
                words(&patterns, o.archive + rings[i]->off + 32, 128);
            }
    }
    /* StageUI uses ASCII digits and colon, life icons, the ring container, its
     * animated ring and the special ring. Keep keys in tile order. */
    Array *frames = &d[0];
    Record digits[11];
    int n1119 = 0, ndigits = 0;
    for (int i = 0; i < o.n; i++)
        if (o.r[i].anim == 1119) {
            if (n1119 >= 15 && n1119 < 26) digits[ndigits++] = o.r[i];
            n1119++;
        }
    check(ndigits);
    for (int i = 0; i < o.n; i++) {
        const Record *r = &o.r[i];
        if (!((r->key >= digits[0].key && r->key <= digits[ndigits-1].key) || (r->anim >= 1125 && r->anim <= 1128))) continue;
        const u8 *pal = o.archive + r->off;
        if (map_find(&banks, pal, 32) < 0) {
            map_add(&banks, pal, 32, palettes.n / 16);
            words(&palettes, pal, 32);
        }
        check(r->w <= 64 && r->h <= 32 && r->size == (u32)((r->w+15)/16 * ((r->h+15)/16) * 128));
        push(&frames->v, r->key & 65535), push(&frames->v, r->key >> 16), push(&frames->v, patterns.n / 64);
        push(&frames->v, banks.e[map_find(&banks, pal, 32)].value);
        push(&frames->v, (r->w+15)/16), push(&frames->v, r->size / 128);
        words(&patterns, o.archive + r->off + 32, r->size);
    }
    /* Reserve fixed sprite palette 8 for Cream's companion Cheese (anim 455). */
    int cheese_pal = palettes.n / 16;
    for (int i = 0; i < o.n && !cheese; i++)
        if (o.r[i].anim == 455) cheese = &o.r[i];
    words(&palettes, o.archive + cheese->off, 32);
    check(palettes.n <= 256 && patterns.n + 0x2000 <= 0xff00);
    frames->name = "hud_frames";
    d[1].name = "hud_font";
    hud_font(&o, digits, ndigits, &d[1].v);
    d[2].name = "hud_font_key";
    push(&d[2].v, digits[0].key & 65535), push(&d[2].v, digits[0].key >> 16);
    d[3] = (Array){ "actor_tiles", patterns };
    d[4] = (Array){ "actor_colors", palettes };
    /* Each playable character's primary 16-color Tetsu palette. */
    d[5].name = "player_colors";
    for (int c = 0; c < 5; c++)
        for (int i = 0; i < o.n; i++)
            if (o.r[i].anim == CHARACTERS[c].lo) { words(&d[5].v, o.archive + o.r[i].off, 32); break; }
    /* Offline-converted boost afterimage (SA2_CHAR_ANIM_BOOST_PALETTE) and
     * attack FX palettes, Sonic to Amy. */
    static const int extra[2][5] = { {5, 8, 21, 26, 36}, {2, 7, 14, 23, 14} };
    d[6].name = "player_boost_colors", d[7].name = "player_fx_colors";
    for (int k = 0; k < 2; k++)
        for (int c = 0; c < 5; c++) {
            u16 v[16];
            int id = extra[k][c];
            pal_colors(fmt("../../graphics/sa2/obj_palettes/pal_%s%d.pal", id < 10 ? "00" : "0", id), 0, 16, v);
            for (int i = 0; i < 16; i++) push(&d[6 + k].v, v[i]);
        }
    /* All 5 playable characters, sector-aligned in build/player.bin. Each bank
     * loads into VDC0 (fixed) + KRAM Page 1 (overflow) on character change. The
     * rest of VDC0 takes the object pieces that do not fit on VDC1. */
    int fixed = 752, hud_pats = patterns.n / 64;
    Buf all = {0};
    d[8].name = "player_layout", d[9].name = "player_sectors", d[10].name = "player_table";
    d[11].name = "race_poses", d[12].name = "cheese_palette";
    for (int c = 0; c < 5; c++) {
        Packed p = pack_character(c, &o, fixed, hud_pats);
        for (int i = 0; i < 4; i++) push(&d[11].v, p.race_ends[i]);
        check(p.meta[0] <= 16 && 32 + 880 + 2*p.meta[3] <= 936);
        int start = all.n / 2048, sectors = p.blob.n / 2048;
        put(&all, p.blob.p, p.blob.n);
        push(&d[10].v, start), push(&d[10].v, sectors);
        for (int i = 0; i < 11; i++) push(&d[10].v, p.meta[i]);
        if (c == 0) {
            for (int i = 0; i < 7; i++) push(&d[8].v, p.meta[i]);
            push(&d[9].v, sectors);
        }
    }
    push(&d[12].v, cheese_pal);
    out("build/player.bin", &all);
    return 13;
}

void gen_pack(const char *root, const char *header) {
    Array d[15] = {0};
    Data meta = fs_read(fmt("%s/fg/metatiles.tilemap2", root));
    int nmeta = meta.n / 2;
    int n = sprites(d);
    /* The act tileset, with flips resolved into patterns. */
    Image png = img_read(fmt("%s/fg/tileset.png", root));
    check(png.w == 8 && png.grey);
    Map patterns = {0};
    u8 blank[64] = {0};
    map_add(&patterns, blank, 64, 0);
    Array *terrain = &d[n], *lookup = &d[n+1];
    terrain->name = "terrain", lookup->name = "terrain_lookup";
    Ints entries = {0};
    for (int i = 0; i < nmeta; i++) {
        int desc = get16(meta.p + 2*i), base = (desc & 1023) * 64;
        int flip = (desc & 1024 ? 7 : 0) | (desc & 2048 ? 56 : 0);
        u8 tile[64];
        check(base + 64 <= png.w * png.h);
        for (int k = 0; k < 64; k++) tile[k] = 15 - png.pix[base + (k ^ flip)] / 17;
        push(&entries, (desc & 0xf000) | map_add(&patterns, tile, 64, 0));
    }
    check(patterns.n <= 4096);
    for (int p = 0; p < patterns.n; p++) {
        const u8 *t = patterns.e[p].key;
        for (int i = 0; i < 64; i += 4) push(&terrain->v, t[i] << 12 | t[i+1] << 8 | t[i+2] << 4 | t[i+3]);
    }
    /* The low 12 bits include both flip flags. Preserve the source palette. */
    for (int i = 0; i < 4096; i++) push(&lookup->v, 0);
    for (int i = 0; i < nmeta; i++) lookup->v.v[get16(meta.p + 2*i) & 4095] = entries.v[i] & 4095;
    for (int i = 0; i < nmeta; i++) {
        int desc = get16(meta.p + 2*i);
        check(((desc & 0xf000) | lookup->v.v[desc & 4095]) == entries.v[i]);
    }
    for (int f = 0; f < 2; f++) {
        Data grid = fs_read(fmt("%s/fg/map_%s.bin", root, f ? "back" : "front"));
        int max = 0;
        for (size_t i = 0; i < grid.n; i += 2) max = imax(max, get16(grid.p + i));
        check(grid.n == 206*32*2 && max*144 + 144 <= nmeta);
    }
    Buf h = {0};
    int dir = 0;
    for (int i = 2; i < d[10].v.n; i += 13) dir = imax(dir, d[10].v.v[i]);
    putf(&h, "#define PLAYER_DIR_SECTORS %d\n", dir);
    for (int a = 0; a < n + 2; a++) {
        int disc = a >= n;
        if (disc) puts_(&h, "#ifndef PCFX_DISC\n");
        putf(&h, "static const %s %s[] __attribute__((section(\".act_graphics\"))) = {\n",
             a == 10 ? "unsigned int" : "unsigned short", d[a].name);
        for (int i = 0; i < d[a].v.n; i++) {
            putd(&h, d[a].v.v[i]);
            put8(&h, ',');
            if (i % 16 == 15 || i == d[a].v.n - 1) put8(&h, '\n');
        }
        puts_(&h, "};\n");
        if (disc) puts_(&h, "#endif\n");
    }
    out(header, &h);
}
