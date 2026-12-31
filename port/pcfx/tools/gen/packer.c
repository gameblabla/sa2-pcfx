/* Make the static site from a finished PC-FX build and the ROMs.
 *
 *     pcfxgen site SITE_DIR europe.gba [usa.gba japan.gba]
 *
 * Run it in port/pcfx after `make cd`. It needs the flac command. A bundle holds
 * copy lists into the ROM and the bytes that no ROM supplies. */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>
#include <zlib.h>
#include "formats.h"
#include "host.h"

static void run_steps(void) {
    gen_objects();
    gen_pack("../../data/sa2/maps/zone_1/act_1/tilemaps", "build/leaf.h");
    gen_screens("-", "-");
    gen_acts("-", "-");
    gen_actors(), gen_title(), gen_charsel(), gen_coursesel(), gen_menus(), gen_race(), gen_scenes(), gen_sfx();
}

/* Express target as copies from source. */
#define HB 22
#define MIN_MATCH 12
static u32 hash8(const u8 *p) {
    u64 v;
    memcpy(&v, p, 8);
    return (v * 0x9E3779B97F4A7C15ull) >> (64 - HB);
}
static void match(const u8 *s, long n, const u8 *t, long m, Buf *ops, Buf *lit) {
    int *head = malloc(sizeof *head << HB), *next = malloc(sizeof *next * (n + 1));
    memset(head, -1, sizeof *head << HB);
    for (long i = n - 8; i >= 0; i--) { u32 k = hash8(s + i); next[i] = head[k]; head[k] = i; }
    long start = 0, i = 0, expect = -1;
    while (i < m) {
        long best = 0, at = 0;
        if (i + 8 <= m) {
            /* Data usually continues where the last copy left off. */
            if (expect >= 0 && expect + (i - start) < n) {
                long p = expect + (i - start), l = 0;
                while (i + l < m && p + l < n && t[i + l] == s[p + l]) l++;
                best = l, at = p;
            }
            int tries = 128;
            for (int p = head[hash8(t + i)]; p >= 0 && tries--; p = next[p]) {
                long l = 0;
                while (i + l < m && p + l < n && t[i + l] == s[p + l]) l++;
                if (l > best) best = l, at = p;
            }
        }
        if (best >= MIN_MATCH) {
            put32(ops, i - start), put32(ops, best), put32(ops, at);
            put(lit, t + start, i - start);
            i += best, start = i, expect = at + best;
        } else i++;
    }
    if (start < m) {
        put32(ops, m - start), put32(ops, 0), put32(ops, 0);
        put(lit, t + start, m - start);
    }
    free(head), free(next);
}

static void add_recipe(Buf *box, const char *region, const char *name, Data source, Data target) {
    Buf ops = {0}, lit = {0}, check_ = {0};
    match(source.p, source.n, target.p, target.n, &ops, &lit);
    apply((Data){ ops.p, ops.n }, (Data){ lit.p, lit.n }, source.p, source.n, &check_);
    check(check_.n == target.n && !memcmp(check_.p, target.p, target.n));
    add_section(box, fmt("%s.ops", name), ops.p, ops.n);
    add_section(box, fmt("%s.lit", name), lit.p, lit.n);
    size_t nonzero = 0;
    for (size_t i = 0; i < lit.n; i++) nonzero += !!lit.p[i];
    printf("%-7s %-9s %10zu bytes, %8zu from the bundle, %8zu of those nonzero\n", region, name, target.n, lit.n, nonzero);
}

static int ends(const char *s, const char *tail) {
    size_t n = strlen(s), t = strlen(tail);
    return n >= t && !memcmp(s + n - t, tail, t);
}

/* The index entry and the bytes to look for in the ROM, for one input file. */
static void encode(const char *path, Buf *idx, Buf *joined) {
    int kind = RAW, mode = 0, colors = 0, w = 0, h = 0;
    Buf data = {0};
    if (ends(path, ".png")) {
        Image m = img_read(path);
        w = m.w, h = m.h;
        int tiled = !(w % 8 || h % 8);
        if (!m.grey && tiled) {
            int top = 0;
            for (int i = 0; i < w*h; i++) top = imax(top, m.pix[i]);
            int n = imin(m.ncolors, 16);
            for (mode = 0; mode < 4; mode++) {
                Buf words = {0};
                int same = 1;
                for (int i = 0; i < n; i++) {
                    const u8 *c = m.pal + 3*i;
                    int v = c[0] >> 3 | c[1] >> 3 << 5 | c[2] >> 3 << 10;
                    for (int k = 0; k < 3; k++) same &= expand(mode, v >> 5*k & 31) == c[k];
                    put16(&words, v);
                }
                if (same && top < 16) { kind = PNG4, colors = n, put(&data, words.p, words.n); break; }
            }
        } else if (tiled) {
            kind = PNGL, mode = 0;
            for (int i = 0; i < w*h; i++) check(m.pix[i] % 17 == 0), m.pix[i] = 15 - m.pix[i] / 17;
        }
        if (kind == RAW) die(fmt("%s: unhandled PNG layout", path));
        for (int ty = 0; ty < h; ty += 8)
            for (int tx = 0; tx < w; tx += 8)
                for (int y = ty; y < ty + 8; y++)
                    for (int x = tx; x < tx + 8; x += 2) put8(&data, m.pix[y*w + x] | m.pix[y*w + x + 1] << 4);
    } else {
        Data file = fs_read(path);
        const char *text = (const char *)file.p;
        if (ends(path, "special_stage/data.c")) {
            /* Only what scenes.c reads from the C file, not the file itself. */
            const char *p = skip_past(text, "gUnknown_080DF2F8[] = {"), *end = skip_past(p, "};") - 2;
            puts_(&data, "gUnknown_080DF2F8[] = {");
            int first = 1;
            for (; p < end; p++) {
                if (!strncmp(p, "SPRITE_ARRAY_END", 16)) { puts_(&data, " SPRITE_ARRAY_END "); p += 15; first = 1; continue; }
                if (p[0] != '{' || p[1] != ' ' || p[2] < '0' || p[2] > '9') continue;
                const char *q = p + 2;
                while (*q >= '0' && *q <= '9') q++;
                if (*q != ',') continue;
                if (!first) puts_(&data, " ");
                first = 0;
                puts_(&data, "{ "), put(&data, p + 2, q - p - 2), puts_(&data, ",");
            }
            puts_(&data, "};\n");
        } else if (ends(path, ".c")) {
            int dusk = ends(path, "final_ending_land.c");
            check(dusk || ends(path, "extra_ending_fall.c"));
            const char *p = skip_past(text, dusk ? "gUnknown_080E1AF4[0x10] = {" : "gUnknown_080E15C8[][0x20] = {");
            const char *end = skip_past(p, dusk ? "}" : "\n};");
            i64 v;
            kind = TABLE, mode = dusk ? TABLE_DUSK : TABLE_GLOW;
            while (next_number(&p, end, &v)) {
                if (dusk) put16(&data, v);
                else put8(&data, v);
            }
        } else if (ends(path, ".pal") && !strncmp(text, "JASC-PAL", 8)) {
            const char *s = text + 8;
            parse_int(&s);
            int n = parse_int(&s);
            for (mode = 0; mode < 4 && kind == RAW; mode++) {
                const char *p = s;
                Buf words = {0}, again = {0};
                for (int i = 0; i < n; i++) {
                    int r = parse_int(&p), g = parse_int(&p), b = parse_int(&p);
                    put16(&words, r >> 3 | g >> 3 << 5 | b >> 3 << 10);
                }
                jasc_text(words.p, n, mode, &again);
                if (again.n == file.n && !memcmp(again.p, file.p, file.n)) kind = JASC, put(&data, words.p, words.n);
            }
            mode = kind == JASC ? mode - 1 : 0;
        }
        if (kind == RAW && !data.n) put(&data, file.p, file.n);
    }
    put8(idx, kind), put8(idx, mode), put16(idx, colors), put16(idx, w), put16(idx, h);
    put32(idx, data.n), put16(idx, strlen(path)), puts_(idx, path);
    put(joined, data.p, data.n);
}

static Data whole(const Buf *b) { return (Data){ b->p, b->n }; }

static void write_gzip(const char *path, const Buf *b) {
    gzFile f = gzopen(path, "wb9");
    if (!f || gzwrite(f, b->p, b->n) != (int)b->n || gzclose(f) != Z_OK) die(fmt("cannot write %s", path));
}

static void names(Buf *b, const Map *m) {
    for (int i = 0; i < m->n; i++) put(b, m->e[i].key, m->e[i].len), put8(b, 0);
}

static int compare_names(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

static void json_string(Buf *o, const u8 *s, size_t n) {
    put8(o, '"');
    for (size_t i = 0; i < n; i++)
        if (s[i] == '\n') puts_(o, "\\n");
        else if (s[i] == '"' || s[i] == '\\') put8(o, '\\'), put8(o, s[i]);
        else put8(o, s[i]);
    put8(o, '"');
}

static void command(const char *c) { if (system(c)) die(fmt("failed: %s", c)); }

/* Copy the page, compress the music and write site.json. */
static void write_site(const char *site, const char *roms_json) {
    DIR *dir = opendir("web/static");
    check(dir);
    for (struct dirent *e; (e = readdir(dir));) {
        if (e->d_name[0] == '.') continue;
        Data d = host_read(fmt("web/static/%s", e->d_name));
        fs_write(fmt("%s/%s", site, e->d_name), d.p, d.n);
    }
    closedir(dir);
    Data cue = host_read("build/sa2fx.cue");
    Buf json = {0}, flac = {0};
    putf(&json, "{\"roms\":{%s},\"cue\":", roms_json);
    json_string(&json, cue.p, cue.n);
    puts_(&json, ",\"tracks\":[");
    const char *s = (const char *)cue.p;
    int count = 0;
    puts_(&flac, "set -e\n: ");
    while ((s = find(s, "FILE \""))) {
        s += 6;
        const char *end = skip_past(s, "\"") - 1;
        char *name = alloc(end - s + 1);
        memcpy(name, s, end - s);
        Data d = host_read(fmt("build/%s", name));
        char digest[41];
        sha1_hex(d.p, d.n, digest);
        putf(&json, "%s{\"file\":\"%s\",\"bytes\":%u,\"sha1\":\"%s\"", count++ ? "," : "", name, (unsigned)d.n, digest);
        if (!strcmp(name, "sa2fx.bin")) puts_(&json, ",\"data\":true}");
        else {
            char *stem = fmt("%s", name);
            *strrchr(stem, '.') = 0;
            putf(&json, ",\"flac\":\"audio/%s.flac\"}", stem);
            putf(&flac, "\nflac --best --silent --force --force-raw-format --endian=little --sign=signed --channels=2 "
                 "--bps=16 --sample-rate=44100 -o '%s/audio/%s.flac' 'build/%s' &", site, stem, name);
        }
        if (count % 8 == 0) puts_(&flac, "\nwait");
    }
    puts_(&json, "]}");
    puts_(&flac, "\nwait\n");
    fs_write(fmt("%s/site.json", site), json.p, json.n);
    put8(&flac, 0);
    command((char *)flac.p);
    fs_write(fmt("%s/.nojekyll", site), "", 0);
}

int make_site(int argc, char **argv) {
    if (argc < 2) die("usage: pcfxgen site SITE_DIR ROM...");
    const char *site = argv[0];
    command(fmt("mkdir -p '%s/audio'", site));
    host_record(1);
    run_steps();
    host_record(0);
    const Map *reads = host_reads(), *writes = host_writes();
    /* Inputs are what the converters read and did not make. */
    char **paths = malloc(reads->n * sizeof *paths);
    int npaths = 0;
    for (int i = 0; i < reads->n; i++)
        if (map_find(writes, reads->e[i].key, reads->e[i].len) < 0) paths[npaths++] = (char *)reads->e[i].key;
    qsort(paths, npaths, sizeof *paths, compare_names);
    Buf idx = {0}, joined = {0};
    for (int i = 0; i < npaths; i++) encode(paths[i], &idx, &joined);
    /* What the program is matched against: the ROM, then what was converted. */
    Map sources = {0};
    for (int i = 0; i < writes->n; i++) {
        const char *name = (const char *)writes->e[i].key;
        if (ends(name, ".bin") || ends(name, ".idx") || ends(name, ".h")) map_add(&sources, name, strlen(name), 0);
    }
    Data program = host_read("build/sa2fx.program.bin"), graphics = host_read("build/graphics.bin");
    Buf converted = {0};
    for (int i = 0; i < sources.n; i++) {
        const char *name = (const char *)sources.e[i].key;
        Data d = host_read(name);
        if (ends(name, ".h")) header_arrays((const char *)d.p, &converted);
        else put(&converted, d.p, d.n);
    }
    Map appended = {0};
    const char *list = skip_past((const char *)host_read("Makefile").p, "\nAPPEND := ");
    while (*list && *list != '\n') {
        const char *end = list;
        while (*end && *end != ' ' && *end != '\n') end++;
        map_add(&appended, list, end - list, 0);
        list = *end == ' ' ? end + 1 : end;
    }
    Data image = host_read("build/sa2fx.bin");
    check(image.n % 2352 == 0);
    Buf track = {0}, joined_track = {0};
    for (size_t i = 0; i < image.n; i += 2352) put(&track, image.p + i + 16, 2048);
    put(&joined_track, program.p, program.n);
    for (int i = 0; i < appended.n; i++) {
        Data d = host_read((const char *)appended.e[i].key);
        put(&joined_track, d.p, d.n);
    }

    Buf common = {0}, list_sources = {0}, list_appended = {0}, roms_json = {0};
    char digest[41];
    names(&list_sources, &sources), names(&list_appended, &appended);
    add_section(&common, "program_sources", list_sources.p, list_sources.n);
    add_section(&common, "appended", list_appended.p, list_appended.n);
    sha1_hex(track.p, track.n, digest);
    add_section(&common, "track.sha1", digest, 40);
    /* The chiptunes are recomposed, so they ship as they are. */
    Data chip = host_read("build/chip.bin");
    add_section(&common, "chip.bin", chip.p, chip.n);
    write_gzip(fmt("%s/common.bin.gz", site), &common);

    static const char *const known[][2] = { {"europe", "sa2_europe"}, {"usa", "sa2"}, {"japan", "sa2_japan"} };
    for (int r = 1; r < argc; r++) {
        Data rom = host_read(argv[r]);
        sha1_hex(rom.p, rom.n, digest);
        const char *region = 0;
        for (int i = 0; i < 3; i++)
            if (!strncmp((const char *)host_read(fmt("../../%s.sha1", known[i][1])).p, digest, 40)) region = known[i][0];
        if (!region) die(fmt("unknown ROM, SHA-1 %s", digest));
        putf(&roms_json, "%s\"%s\":\"%s\"", r > 1 ? "," : "", digest, region);
        Buf box = {0}, streams = {0}, source = {0};
        put(&source, rom.p, rom.n);
        for (int i = 0; i < npaths; i++) {
            char *packed = fmt("%s.rl", paths[i]);
            if (!fs_exists(packed)) continue;
            Data rl = host_read(packed);
            const u8 *at = memmem(rom.p, rom.n, rl.p, rl.n);
            if (!at) continue;
            put32(&streams, at - rom.p);
            unrl(rom.p, rom.n, at - rom.p, &source);
        }
        add_section(&box, "streams", streams.p, streams.n);
        add_section(&box, "inputs.idx", idx.p, idx.n);
        add_recipe(&box, region, "inputs", whole(&source), whole(&joined));
        Buf with_rom = {0};
        put(&with_rom, rom.p, rom.n), put(&with_rom, converted.p, converted.n);
        add_recipe(&box, region, "program", whole(&with_rom), program);
        add_recipe(&box, region, "graphics", rom, graphics);
        add_recipe(&box, region, "track", whole(&joined_track), whole(&track));
        write_gzip(fmt("%s/%s.bin.gz", site, region), &box);
    }
    put8(&roms_json, 0);
    write_site(site, (char *)roms_json.p);
    return 0;
}
