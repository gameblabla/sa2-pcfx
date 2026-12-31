/* Linked GBA 4bpp tiles, including flips, as KING character data; the scenery
 * behind an act; and WavesBackgroundAnim. */
#include "gen.h"

void terrain_bank(const u8 *tiles, size_t bytes, const int *desc, int n, Buf *o) {
    Map patterns = {0};
    u8 zero[32] = {0}, seen[4096] = {0};
    u16 lookup[4096] = {0};
    map_add(&patterns, zero, 32, 0);
    for (int d = 0; d < n; d++) {
        int key = desc[d] & 4095;
        if (seen[key]) continue;
        seen[key] = 1;
        size_t start = (key & 1023) * 32;
        check(start + 32 <= bytes);
        int flip = (key & 1024 ? 7 : 0) | (key & 2048 ? 56 : 0);
        u8 pattern[32];
        for (int w = 0; w < 16; w++) {
            int word = 0;
            for (int i = w * 4; i < w * 4 + 4; i++) {
                int at = i ^ flip;
                word = word << 4 | (tiles[start + at/2] >> (at & 1) * 4 & 15);
            }
            /* Each little-endian KING word presents the highest nibble first. */
            set16(pattern + 2*w, word);
        }
        lookup[key] = map_add(&patterns, pattern, 32, 0);
    }
    check(patterns.n <= 4096);
    for (int i = 0; i < 4096; i++) put16(o, lookup[i]);
    for (int i = 0; i < patterns.n; i++) put(o, patterns.e[i].key, 32);
}

void animated_bank(const u8 *tiles, size_t bytes, const int *desc, int n, int stride, int count, int delay,
                   const u8 *extra, size_t extra_bytes, Buf *bank, Buf *animation) {
    int *keys = alloc(4096 * sizeof *keys), *rest = alloc(n * sizeof *rest), nkeys = 0, nrest = 0;
    if (count) {
        check(stride && !(stride % 32) && delay);
        check(extra_bytes == (size_t)stride * (count - 1));
        u8 moving[4096] = {0};
        for (int i = 0; i < n; i++)
            if ((desc[i] & 1023) * 32 < stride) moving[desc[i] & 4095] = 1;
            else rest[nrest++] = desc[i];
        for (int k = 0; k < 4096; k++)
            if (moving[k]) keys[nkeys++] = k;
    }
    if (!count || !nkeys) {
        terrain_bank(tiles, bytes, desc, n, bank);
        zeros(animation, 8);
        return;
    }
    Buf fixed = {0}, frames = {0};
    terrain_bank(tiles, bytes, rest, nrest, &fixed);
    int first = (fixed.n - 8192) / 32;
    check(first + nkeys <= 4096);
    for (int i = 0; i < nkeys; i++) set16(fixed.p + keys[i]*2, first + i);
    for (int f = 0; f < count; f++) {
        Buf converted = {0};
        terrain_bank(f ? extra + (f-1)*(size_t)stride : tiles, stride, keys, nkeys, &converted);
        for (int i = 0; i < nkeys; i++)
            put(&frames, converted.p + 8192 + get16(converted.p + keys[i]*2) * 32, 32);
    }
    int size = nkeys * 32;
    put(bank, fixed.p, fixed.n);
    put(bank, frames.p, size);
    put16(animation, first), put16(animation, size), put16(animation, count), put16(animation, delay);
    put(animation, frames.p + size, frames.n - size);
}

/* True Area 53 has a 256x160 picture: the planet at the top, then stars. A copy
 * of it below would show a second planet, so the other 80 lines are star rows in
 * a new order, some of them mirrored. (source row, mirrored, columns moved) */
static const int STARS[][3] = { {17,1,5}, {14,0,11}, {19,1,19}, {12,0,23}, {16,1,13},
                                {13,1,27}, {18,0,9}, {15,1,21}, {12,1,3}, {17,0,15} };

static void palette(const char *dir, const char **lines) {
    const char *path = fmt("%s/palette.pal", dir), *s = (const char *)fs_read(path).p;
    for (int i = 0; i < 3; i++) s = skip_past(s, "\n");
    for (int i = 0; i < 256; i++) check(*s), lines[i] = s, s = skip_past(s, "\n");
    check(!*s);
}
static int same_line(const char *a, const char *b) {
    while (*a == *b && *a != '\n' && *a) a++, b++;
    return (*a == '\r' || *a == '\n' || !*a) && (*b == '\r' || *b == '\n' || !*b);
}

void scenery_bank(const u8 *data, size_t bytes, u32 base, u32 bg, const char *root, const char *name,
                  const int *fg, int nfg, Buf *o) {
    const char *colors[256], *sky[256];
    palette(fmt("%s/tilemaps/fg", root), colors);
    u16 bat[4096] = {0};
    Buf converted = {0};
    const u8 *patterns = (const u8[32]){0};
    size_t npatterns = 32;
    if (bg) {
        const u8 *h = data + (bg - base);
        int width = get16(h), height = get16(h + 2);
        u32 tiles = get32(h + 8), size = get32(h + 12), grid = get32(h + 24);
        check(width == 32 && height > 0 && height <= 64);
        check(base <= grid && grid <= base + bytes - width*height*2);
        check(base <= tiles && tiles <= base + bytes - size);
        int *entries = alloc(32 * 64 * sizeof *entries);
        for (int i = 0; i < width * height; i++) entries[i] = get16(data + grid - base + 2*i);
        if (find(name, "act_ta53")) {
            check(height == 20);
            for (int s = 0; s < 10; s++) {
                int line[32];
                for (int x = 0; x < 32; x++)
                    line[x] = STARS[s][1] ? entries[STARS[s][0]*32 + 31 - x] ^ 0x400 : entries[STARS[s][0]*32 + x];
                for (int x = 0; x < 32; x++) entries[(20 + s)*32 + x] = line[(x + STARS[s][2]) % 32];
            }
            height = 30;
        }
        terrain_bank(data + tiles - base, size, entries, width * height, &converted);
        patterns = converted.p + 8192, npatterns = converted.n - 8192;
        for (int i = 0; i < 4096; i++) {
            int d = entries[(i/64 % height) * width + i % width];
            bat[i] = (d & 0xf000) | get16(converted.p + 2*(d & 4095));
        }
        /* zone_final acts carry their own sky, the zones share their first act's. */
        const char *source = root;
        if (!find(root, "/zone_final/")) {
            char *p = fmt("%s", root), *end = p + strlen(p);
            while (*end != '/') end--;
            *end = 0;
            source = fmt("%s/act_1", p);
        }
        palette(fmt("%s/tilemaps/bg", source), sky);
        u8 used[16] = {0}, banks[16] = {0};
        for (int i = 0; i < nfg; i++) used[fg[i] >> 12] = 1;
        for (int i = 0; i < width * height; i++) banks[entries[i] >> 12] = 1;
        for (int b = 0; b < 16; b++) {
            if (!banks[b]) continue;
            for (int i = b*16; i < b*16 + 16; i++) check(!used[b] || same_line(colors[i], sky[i]));
            for (int i = b*16; i < b*16 + 16; i++) colors[i] = sky[i];
        }
    }
    check(npatterns <= 2048 * 32);
    put32(o, npatterns);
    for (int i = 0; i < 256; i++) {
        const char *s = colors[i];
        int r = parse_int(&s), g = parse_int(&s), b = parse_int(&s);
        put16(o, color(r, g, b));
    }
    for (int i = 0; i < 4096; i++) put16(o, bat[i]);
    put(o, patterns, npatterns);
}

static u32 map_symbol(const char *map, const char *name) {
    const char *s = map;
    size_t n = strlen(name);
    while ((s = find(s, name))) {
        if ((s[n] == '\n' || !s[n]) && s > map && s[-1] == ' ') {
            const char *line = s;
            while (line > map && line[-1] != '\n') line--;
            while (*line == ' ') line++;
            u32 v = 0;
            for (; *line != ' '; line++) v = v * 16 + (*line <= '9' ? *line - '0' : *line - 'a' + 10);
            return v;
        }
        s += n;
    }
    die(fmt("no symbol %s", name));
}

/* WavesBackgroundAnim as eleven 256x240 KING BG3 pages. */
void waves(Buf *pages) {
    const char *map = (const char *)fs_read("build/screens.map").p;
    const u8 *raw = fs_read("build/screens.raw").p;
    u32 tiles = map_symbol(map, "_Tiles_intro_water"), grid = map_symbol(map, "_Tilemap_intro_water");
    u8 *texture = alloc(65536);
    for (int y = 0; y < 256; y++)
        for (int x = 0; x < 256; x++)
            texture[y*256 + x] = raw[tiles + raw[grid + y/8*32 + x/8]*64 + y%8*8 + x%8];
    /* Each tile row spans at most two brightness steps. Pack both in one
     * 16-color bank. Keep banks 0-4 for the sky, 12-13 for credits. */
    static const int banks[] = { 5, 6, 7, 8, 9, 10, 11, 14, 15 };
    static const double at[] = { 0, .01875, .05, .0875, .13125, .2, .2875, .4125, .6 };
    int band[240], line = 0;
    struct { int pa, center, v; } scan[240];
    for (int y = 0; y < 240; y++) {
        for (int i = 0; i < 9; i++)
            if (y >= (int)(at[i] * 240)) band[y] = i;
        /* Same Q8 divisions, centering and 31.5 line reset as the C task. */
        int pa = 2 * (65536 / (8 * imax(1, y - 1)));
        scan[y].pa = pa;
        scan[y].center = (int)(((i64)(256 - 65536/pa) * 128 * pa) >> 8);
        if (pa * line >= 8064) line = 0;
        scan[y].v = line * pa >> 8;
        if (y >= 2) line++;
    }
    for (int phase = 0; phase < 11; phase++) {
        Buf bat = {0}, cg = {0};
        for (int top = 0; top < 240; top += 8) {
            int group = band[top], rows[8][256];
            check(band[top + 7] <= group + 1);
            for (int y = top; y < top + 8; y++) {
                int pa = scan[y].pa, center = scan[y].center, *row = rows[y - top], flat = 1;
                const u8 *tex = texture + (scan[y].v + phase*3) * 256;
                for (int x = 0; x < 256; x++) {
                    row[x] = tex[((x*pa - center) >> 8) & 255];
                    flat &= row[x] == row[0];
                }
                /* Near the horizon a power-of-two step can hit the same ripple
                 * for the entire scanline. Spread the samples by one texture
                 * period across the row, preserving its center. */
                if (flat)
                    for (int x = 0; x < 256; x++) {
                        row[x] = tex[((x*pa - center + (x-128)*16) >> 8) & 255];
                        flat &= row[x] == row[0];
                    }
                check(!flat);
                for (int x = 0; x < 256; x++) row[x] = row[x] - 224 + (band[y] - group) * 6;
            }
            for (int left = 0; left < 256; left += 8) {
                put16(&bat, banks[group] << 12 | (bat.n / 2));
                for (int r = 0; r < 8; r++)
                    for (int x = left; x < left + 8; x += 4)
                        put16(&cg, (rows[r][x] << 12 | rows[r][x+1] << 8 | rows[r][x+2] << 4 | rows[r][x+3]) & 0xffff);
            }
        }
        put(pages, bat.p, bat.n);
        zeros(pages, 128);
        put(pages, cg.p, cg.n);
    }
    check(pages->n % 32768 == 0);
}
