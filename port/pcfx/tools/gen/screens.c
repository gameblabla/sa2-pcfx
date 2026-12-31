/* Resolve the decomp's tilemap IDs once, then bank non-act screens
 * individually. */
#include "gen.h"

typedef struct { u32 address, size; const char *name; } Symbol;
static Map by_name, by_address;
static Symbol *symbols;

static void read_map(const char *path) {
    const char *s = (const char *)fs_read(path).p;
    int n = 0, cap = 0;
    while (*s) {
        const char *field[6], *end = s;
        int len[6], count = 0;
        while (*end && *end != '\n') {
            while (*end == ' ' || *end == '\t') end++;
            if (!*end || *end == '\n') break;
            const char *start = end;
            while (*end && *end != ' ' && *end != '\t' && *end != '\n') end++;
            if (count < 6) field[count] = start, len[count] = end - start;
            count++;
        }
        if (count == 5 && *field[4] == '_') {
            u32 v[2];
            for (int k = 0; k < 2; k++) {
                const char *p = field[k*2];
                v[k] = 0;
                for (int i = 0; i < len[k*2]; i++) v[k] = v[k]*16 + (p[i] <= '9' ? p[i] - '0' : p[i] - 'a' + 10);
            }
            if (n == cap) {
                Symbol *q = alloc((cap = cap*2 + 256) * sizeof *q);
                if (n) memcpy(q, symbols, n * sizeof *q);
                symbols = q;
            }
            char *name = alloc(len[4] + 1);
            memcpy(name, field[4], len[4]);
            symbols[n] = (Symbol){ v[0], v[1], name };
            /* The last symbol at an address or with a name wins. */
            int i = map_add(&by_address, &v[0], 4, n);
            by_address.e[i].value = n;
            i = map_add(&by_name, name, len[4], n);
            by_name.e[i].value = n;
            n++;
        }
        s = *end ? end + 1 : end;
    }
}
static const Symbol *named(const char *name) {
    int i = map_find(&by_name, name, strlen(name));
    if (i < 0) die(fmt("no symbol %s", name));
    return &symbols[by_name.e[i].value];
}
static const Symbol *at_address(u32 a) {
    int i = map_find(&by_address, &a, 4);
    check(i >= 0);
    return &symbols[by_address.e[i].value];
}
static int is(const char *a, const char *b) { return !memcmp(a, b, strlen(b) + 1); }

static int tetsu_at(const u8 *p) { return color_555(get16(p)); }

/* KING BG0 replaces the GBA window during the stage name hold. Both black (1)
 * and the character accent (2) must be opaque. */
static void stage_panel(const u8 *data, Buf *o) {
    Map tiles = {0};
    Buf bat = {0};
    for (int top = 0; top < 256; top += 8)
        for (int left = 0; left < 256; left += 8) {
            u8 tile[32];
            int n = 0;
            for (int y = top; y < top + 8; y++)
                for (int start = left; start < left + 8; start += 4) {
                    int word = 0;
                    for (int x = start; x < start + 4; x++) {
                        int accent = y < 16 || y >= 192 + x*3/16;
                        word = word << 4 | (accent ? 2 : 1);
                    }
                    set16(tile + n, word), n += 2;
                }
            put16(&bat, map_add(&tiles, tile, 32, 0));
        }
    u32 colors = named("_sZoneLoadingCharacterColors")->address;
    for (int i = 0; i < 5; i++) put16(o, tetsu_at(data + colors + 2*i));
    put(o, bat.p, bat.n);
    for (int i = 0; i < tiles.n; i++) put(o, tiles.e[i].key, 32);
}

static void convert(const u8 *data, u32 address, Buf *o) {
    const u8 *h = data + address;
    int w = get16(h), height = get16(h+2), anim = get16(h+4), frames = h[6], delay = h[7];
    u32 tiles = get32(h+8), size = get32(h+12), palette = get32(h+16);
    int offset = get16(h+20), count = get16(h+22);
    u32 grid = get32(h+24);
    const char *name = at_address(address)->name;
    check(at_address(tiles)->size == size && at_address(palette)->size == 512);
    check(offset == 0 && count == 256);
    u16 colors[256];
    for (int i = 0; i < 256; i++) colors[i] = tetsu_at(data + palette + 2*i);
    if (is(name, "_intro_water")) {
        u32 gradient = named("_sWavesBrightnessPalette")->address;
        static const int banks[] = { 5, 6, 7, 8, 9, 10, 11, 14, 15 };
        for (int i = 0; i < 9; i++)
            for (int half = 0; half < 2; half++) {
                /* Clipped whites and quantized cyans can collapse a whole
                 * ripple into a solid line. Keep six luma steps per ramp. */
                int limit = 253;
                for (int j = 5; j >= 0; j--) {
                    int value = tetsu_at(data + gradient + 2*((i+half)*16 + 1 + j));
                    int y = imin(limit, value >> 8);
                    colors[banks[i]*16 + 1 + half*6 + j] = y << 8 | (value & 255);
                    limit = y - 6;
                }
            }
    }
    u32 length = at_address(grid)->size;
    /* Its C header uses DISPLAY_WIDTH/HEIGHT, but the file is GBA-sized. */
    if (is(name, "_character_select_background")) w = 30, height = 20;
    const u8 *raw = data + tiles;
    /* The credits logos use 256-color text mode with 16-bit map entries. */
    int logo = is(name, "_credits_sa2_logo_en") || is(name, "_credits_sa2_logo_jp");
    int cells = w * height, depth;
    u16 *entries = alloc(cells * 2);
    Buf patterns = {0};
    if (logo || length == (u32)cells || length == (u32)((cells + 3) & ~3)) {
        check(size % 64 == 0 && !anim);
        depth = 8;
        for (int i = 0; i < cells; i++) {
            entries[i] = logo ? get16(data + grid + 2*i) : data[grid + i];
            check(entries[i] < size / 64);
        }
        for (u32 i = 0; i < size; i++) put8(&patterns, raw[i ^ 1]);
    } else {
        check((u32)cells*2 <= length && length <= (u32)cells*2 + 3);
        depth = 4;
        int *source = alloc(cells * sizeof *source), *keys = alloc(cells * sizeof *keys), nkeys = 0;
        int *index = alloc(4096 * sizeof *index);
        for (int i = 0; i < cells; i++) source[i] = get16(data + grid + 2*i);
        for (int i = 0; i < 4096; i++) index[i] = -1;
        /* Keep identical tile indices in every frame, even for duplicate pixels. */
        for (int i = 0; i < cells; i++) {
            int key = source[i] & 4095;
            if (index[key] < 0) index[key] = nkeys, keys[nkeys++] = key;
            entries[i] = (source[i] & 0xf000) | index[key];
        }
        const Symbol *extra = 0;
        if (anim) {
            extra = named(fmt("_Tiles_AnimTiles%s", name));
            check(extra->size == (u32)(frames - 1) * anim);
        }
        for (int f = 0; f < (anim ? frames : 1); f++) {
            Buf bank = {0}, converted = {0};
            if (f) put(&bank, data + extra->address + (f-1)*anim, anim), put(&bank, raw + anim, size - anim);
            else put(&bank, raw, size);
            terrain_bank(bank.p, bank.n, source, cells, &converted);
            for (int k = 0; k < nkeys; k++)
                put(&patterns, converted.p + 8192 + get16(converted.p + 2*keys[k])*32, 32);
        }
    }
    put32(o, w), put32(o, height), put32(o, depth), put32(o, patterns.n);
    put32(o, frames ? frames : 1), put32(o, delay), put32(o, 0), put32(o, 0);
    for (int i = 0; i < 256; i++) put16(o, colors[i]);
    for (int i = 0; i < cells; i++) put16(o, entries[i]);
    put(o, patterns.p, patterns.n);
}

void link_screens(const char *core, const char *linker);

void gen_screens(const char *core, const char *linker) {
    if (core[0] != '-') link_screens(core, linker);
    Data data = fs_read("build/screens.raw");
    read_map("build/screens.map");
    const Symbol *table = named("_gDiscTilemaps");
    Buf archive = {0}, header = {0};
    Map seen = {0};
    struct { int sector, size; } done[512];
    int count = 0, largest = 0;
    puts_(&header, "static const struct { unsigned sector, bytes; } screens[] = {\n");
    for (u32 i = 94; i < table->size / 4; i++) {
        u32 address = get32(data.p + table->address + 4*i);
        if (!address) continue;
        int s = map_find(&seen, &address, 4);
        if (s < 0) {
            Buf record = {0};
            convert(data.p, address, &record);
            if (is(at_address(address)->name, "_stage_1_bg_0_copy")) {
                Buf panel = {0};
                stage_panel(data.p, &panel);
                set32(record.p + 28, panel.n);
                put(&record, panel.p, panel.n);
                check(record.n <= 8192);
            }
            align(&record, 2048);
            s = map_add(&seen, &address, 4, 0);
            check(s < 512);
            done[s].sector = archive.n / 2048, done[s].size = record.n;
            largest = imax(largest, record.n);
            put(&archive, record.p, record.n);
        }
        putf(&header, "    [%u] = { %d, %d }, /* %s */\n", i, done[s].sector, done[s].size, at_address(address)->name);
        count++;
    }
    puts_(&header, "};\n");
    out("build/screens.bin", &archive);
    out("build/screens.h", &header);
    say("%d screen IDs, largest bank %d", count, largest);
}

/* Where screens.h puts a screen. */
int screen_sector(int id) {
    const char *h = (const char *)fs_read("build/screens.h").p;
    h = skip_past(h, fmt("[%d] = { ", id));
    return parse_int(&h);
}
