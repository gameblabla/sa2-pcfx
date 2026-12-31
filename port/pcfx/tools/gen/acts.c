/* Link one sector-aligned image per act at the same V810 address. */
#include "gen.h"

#define BASE 0x1a8000u
#define LIMIT 0x1fc000u

/* The Single Pak's circular map, from the program it sends down the cable.
 *
 * That image is linked at 0x2033000. Its tables point at each other and at
 * tiles that live in a second file. Rings and objects are RL streams. */
static void ring_hunt(Buf *image) {
    const char *root = "../../multi_boot/collect_rings_assets";
    Data file = fs_read(fmt("%s/tilemaps.bin", root)), tiles = fs_read(fmt("%s/maps/stage_tiles.4bpp", root));
    Buf blob = {0};
    put(&blob, file.p, file.n);
    u32 linked = 0x2033000, base = BASE + image->n;
    u32 t[5];
    for (int i = 0; i < 5; i++) t[i] = get32(blob.p + 4 + 4*i) - linked;
    u32 collision = t[0], rings = t[1], objects = t[2], front = t[3], back = t[4];
    const u32 fix[][2] = { {collision, 6}, {front+16, 1}, {back+16, 1}, {front+24, 2}, {back+24, 2} };
    for (int i = 0; i < 5; i++)
        for (u32 at = fix[i][0]; at < fix[i][0] + 4*fix[i][1]; at += 4)
            set32(blob.p + at, get32(blob.p + at) - linked + base);
    for (int i = 0; i < 2; i++) {
        u32 table = i ? back : front;
        check(get32(blob.p + table + 12) == tiles.n);
        set32(blob.p + table + 8, base + blob.n);
    }
    Buf data = {0};
    put(&data, image->p, image->n);
    put(&data, blob.p, blob.n);
    put(&data, tiles.p, tiles.n);
    u32 streams[4];
    u8 empty[16] = {0};
    set32(empty, 16 << 8), set32(empty + 4, 1), set32(empty + 8, 1);
    for (int s = 0; s < 4; s++) {
        /* Only rings and objects. There are no enemies and no plain item boxes. */
        Buf raw = {0};
        if (s == 1 || s == 2) put(&raw, empty, 16);
        else {
            u32 at = s ? rings : objects, size = get32(blob.p + at) >> 8;
            at += 4;
            while (raw.n < size) {
                int flag = blob.p[at], count = (flag & 127) + (flag & 128 ? 3 : 1);
                if (flag & 128)
                    for (int k = 0; k < count; k++) put8(&raw, blob.p[at+1]);
                else put(&raw, blob.p + at + 1, count);
                at += flag & 128 ? 2 : 1 + count;
            }
            raw.n = size;
        }
        /* Round the size up like RLUnCompWram's buffers. */
        streams[s] = BASE + data.n;
        put32(&data, raw.n << 8);
        put(&data, raw.p + 4, raw.n - 4);
        zeros(&data, -raw.n & 3);
    }
    u32 background = get32(data.p + 12);
    Buf r = {0};
    put32(&r, base + collision), put32(&r, base + front), put32(&r, base + back), put32(&r, background);
    for (int i = 0; i < 4; i++) put32(&r, streams[i]);
    put(&r, data.p + 32, data.n - 32);
    *image = r;
}

void link_act(const char *core, const char *linker, const char **roots, const char *raw);

/* After the story's acts comes the arena of the two-player ring hunt. */
void gen_acts(const char *core, const char *linker) {
    Buf archive = {0}, index = {0}, tiles = {0};
    for (int zone = 1; zone < 10; zone++)
        for (int slot = 0; slot < (zone < 9 ? 3 : 1); slot++) {
            int hunt = zone == 9;
            const char *act = slot == 0 ? "1" : slot == 1 ? "2" : "boss";
            const char *stem = fmt("zone_%d_act_%s", zone, act), *bg = fmt("zone_%d_act_1_bg", zone);
            if (zone == 8) {
                stem = fmt("zone_final_act_%s", slot == 0 ? "xx" : slot == 1 ? "ta53" : "unused");
                /* XX shares its background with the dummy act. */
                bg = slot ? fmt("%s_bg", stem) : "zone_1_act_dummy_bg";
            }
            /* It borrows the first act's sky and palette. */
            if (hunt) stem = "zone_1_act_1", bg = "zone_1_act_1_bg";
            const char *a = skip_past(stem, "_act_");
            char *zone_name = alloc(a - stem);
            memcpy(zone_name, stem, a - stem - 5);
            const char *act_dir = fmt("../../data/sa2/maps/%s/act_%s", zone_name, a);
            const char *roots[9] = {
                hunt ? 0 : fmt("CollHeader_%s_fg", stem), hunt ? 0 : fmt("MapHeader_%s_fg0", stem),
                hunt ? 0 : fmt("MapHeader_%s_fg1", stem), bg };
            const char *raw_path = fmt("build/act_%d_%d.raw", zone, slot);
            /* Keep each linked act for the web builder; '-' reuses them. */
            if (core[0] != '-') link_act(core, linker, roots, raw_path);
            Data raw = fs_read(raw_path);
            check(raw.n % 2048 == 0 && raw.n <= LIMIT - BASE);
            for (int i = 0; i < 8; i++) {
                u32 ptr = get32(raw.p + 4*i);
                check(roots[i] ? BASE + 40 <= ptr && ptr < BASE + raw.n : ptr == 0);
            }
            Buf data = {0};
            put(&data, raw.p, raw.n);
            if (hunt) ring_hunt(&data), stem = "ring_hunt";
            u32 collision = get32(data.p), front = get32(data.p+4), back = get32(data.p+8), background = get32(data.p+12);
            if (!hunt) {
                static const char *kinds[] = { "interactables", "enemies", "itemboxes", "rings" };
                u32 streams[4];
                for (int k = 0; k < 4; k++) {
                    Data e = fs_read(fmt("%s/entities/%s.bin", act_dir, kinds[k]));
                    check(e.n >= 12 && get32(e.p) >> 8 == e.n);
                    streams[k] = BASE + data.n;
                    put(&data, e.p, e.n);
                    zeros(&data, -e.n & 3);
                }
                for (int k = 0; k < 4; k++) set32(data.p + 16 + 4*k, streams[k]);
            }
            align(&data, 2048);
            const u8 *ct = data.p + (collision - BASE);
            u32 tables[6];
            for (int i = 0; i < 6; i++) {
                tables[i] = get32(ct + 4*i);
                check(BASE <= tables[i] && tables[i] < BASE + data.n);
            }
            int width = get16(ct + 24), height = get16(ct + 26), max_meta = 0;
            u32 fg_tiles = 0, fg_size = 0, fg_meta = 0;
            for (int layer = 0; layer < 2; layer++) {
                const u8 *h = data.p + ((layer ? back : front) - BASE) + 8;
                u32 t = get32(h), size = get32(h+4), palette = get32(h+8), meta = get32(h+16), grid = get32(h+20);
                check(BASE <= t && t <= BASE + data.n - size);
                check(BASE <= palette && palette < BASE + data.n);
                check(meta == tables[2] && grid == tables[3+layer] && get16(h+24) == (u32)width && get16(h+26) == (u32)height);
                check(grid + width*height*2 <= BASE + data.n);
                for (int i = 0; i < width*height; i++) max_meta = imax(max_meta, get16(data.p + grid - BASE + 2*i));
                if (layer == 0) fg_tiles = t, fg_size = size, fg_meta = meta;
                else check(t == fg_tiles && size == fg_size && meta == fg_meta);
            }
            /* The unused final map declares 0x2200 bytes but defines only four.
             * Leave its terrain pointer and length zero instead of reading past it. */
            if (!find(stem, "zone_final_act_unused")) {
                int n = (max_meta + 1) * 144, *desc = alloc(n * sizeof *desc);
                for (int i = 0; i < n; i++) desc[i] = get16(data.p + fg_meta - BASE + 2*i);
                const u8 *h = data.p + (front - BASE) + 4;
                int stride = get16(h), count = h[2], delay = h[3];
                Data extra = { 0, 0 };
                if (count) extra = fs_read(fmt("%s/tilemaps/fg/tileset_anim.4bpp", act_dir));
                Buf bank = {0}, animation = {0}, scenery = {0}, joined = {0};
                animated_bank(data.p + fg_tiles - BASE, fg_size, desc, n, stride, count, delay, extra.p, extra.n,
                              &bank, &animation);
                size_t lookup_at = data.n;
                set32(data.p + 32, BASE + data.n);
                set32(data.p + 36, bank.n - 8192);
                put(&data, bank.p, bank.n);
                scenery_bank(data.p, data.n, BASE, background, act_dir, stem, desc, n, &scenery);
                put(&data, scenery.p, scenery.n);
                put(&data, animation.p, animation.n);
                /* One MSB-first coverage byte per row, shared across tile flips
                 * and animation frames with identical silhouettes. */
                Map masks = {0};
                Buf offsets = {0};
                put(&joined, bank.p + 8192, bank.n - 8192);
                put(&joined, animation.p + 8, animation.n - 8);
                u8 *covers = alloc(joined.n / 32 + 1);
                for (size_t pos = 0; pos < joined.n; pos += 32) {
                    u8 mask[8] = {0};
                    for (int y = 0; y < 8; y++) {
                        u32 row = (u32)get16(joined.p + pos + y*4) << 16 | get16(joined.p + pos + y*4 + 2);
                        for (int x = 0; x < 8; x++) mask[y] |= !!(row & 15u << (28 - x*4)) << (7 - x);
                        covers[pos/32] |= !!mask[y];
                    }
                    put16(&offsets, map_add(&masks, mask, 8, 0) * 8);
                }
                put(&data, offsets.p, offsets.n);
                for (int i = 0; i < masks.n; i++) put(&data, masks.e[i].key, 8);
                /* Bit 15 of a lookup entry: the tile can hide a sprite. An
                 * animated one always counts, since its cells are not written again. */
                int first = get16(animation.p), moving = get16(animation.p + 4);
                for (int i = 0; i < 4096; i++) {
                    int v = get16(bank.p + 2*i);
                    if (covers[v] || (moving && v >= first)) v |= 0x8000;
                    set16(data.p + lookup_at + 2*i, v);
                }
                align(&data, 2048);
            }
            check(data.n <= LIMIT - BASE);
            /* The split view keeps more poses in what these leave free. */
            u32 terrain = get32(data.p + 36);
            u32 scene = terrain ? get32(data.p + 32) - BASE + 8192 + terrain : 0;
            putf(&tiles, "    {%u, %u},\n", terrain, terrain ? get32(data.p + scene) : 0);
            putf(&index, "    { %u, %u }, /* %s */\n", (unsigned)(archive.n / 2048), (unsigned)data.n, stem);
            put(&archive, data.p, data.n);
        }
    Buf header = {0};
    putf(&header, "#define ACT_BASE %uu\nstatic const struct { unsigned sector, bytes; } acts[] = {\n", BASE);
    put(&header, index.p, index.n);
    puts_(&header, "};\nstatic const struct { unsigned terrain, scenery; } act_tiles[] = {\n");
    put(&header, tiles.p, tiles.n);
    puts_(&header, "};\n");
    out("build/level.bin", &archive);
    out("build/acts.h", &header);
}
