/* The browser front end, built with clang for wasm32 without a C library: files
 * live in memory, and the converters' inputs come out of the player's ROM. */
#include "formats.h"

__attribute__((import_name("say"))) void js_say(const char *, size_t);
__attribute__((import_name("fail"))) void js_fail(const char *, size_t);
/* The converters' own reports are for the native build. */
void host_say(const char *s) { (void)s; }
static void progress(const char *s) { js_say(s, strlen(s)); }
void die(const char *msg) {
    js_fail(msg, strlen(msg));
    __builtin_trap();
}

/* The few C library functions clang may call. */
void *memcpy(void *d, const void *s, size_t n) { __asm__ volatile("local.get %0\nlocal.get %1\nlocal.get %2\nmemory.copy 0, 0" :: "r"(d), "r"(s), "r"(n)); return d; }
void *memmove(void *d, const void *s, size_t n) { __asm__ volatile("local.get %0\nlocal.get %1\nlocal.get %2\nmemory.copy 0, 0" :: "r"(d), "r"(s), "r"(n)); return d; }
void *memset(void *d, int c, size_t n) { __asm__ volatile("local.get %0\nlocal.get %1\nlocal.get %2\nmemory.fill 0" :: "r"(d), "r"(c), "r"(n)); return d; }
int memcmp(const void *a, const void *b, size_t n) {
    const u8 *x = a, *y = b;
    for (size_t i = 0; i < n; i++)
        if (x[i] != y[i]) return x[i] - y[i];
    return 0;
}
size_t strlen(const char *s) {
    size_t n = 0;
    while (s[n]) n++;
    return n;
}
int strncmp(const char *a, const char *b, size_t n) {
    for (; n; n--, a++, b++)
        if (*a != *b || !*a) return (u8)*a - (u8)*b;
    return 0;
}

extern u8 __heap_base;
static size_t top;

void *alloc(size_t n) {
    if (!top) top = ((size_t)&__heap_base + 15) & ~(size_t)15;
    n = (n + 15) & ~(size_t)15;
    size_t have = __builtin_wasm_memory_size(0) * 65536;
    if (n > 0x7fffffff - top) die("out of memory");
    if (top + n > have && __builtin_wasm_memory_grow(0, (top + n - have + 65535) / 65536) == (size_t)-1)
        die("out of memory");
    u8 *r = (u8 *)top;
    top += n;
    memset(r, 0, n); /* the space may be reused, see release() */
    return r;
}
__attribute__((export_name("alloc"))) void *js_alloc(size_t n) { return alloc(n); }
/* The disc code keeps no pointers, so its callers may take the space back. */
__attribute__((export_name("mark"))) size_t mark(void) { alloc(0); return top; }
__attribute__((export_name("release"))) void release(size_t to) { top = to; }

typedef struct { Data data; const Image *image; } File;
static Map names;
static File *files;
static int cap;

static File *file(const char *path, int create) {
    int i = map_find(&names, path, strlen(path));
    if (i < 0) {
        if (!create) die(fmt("cannot read %s", path));
        i = map_add(&names, path, strlen(path), 0);
        if (i >= cap) {
            File *f = alloc((cap = cap*2 + 512) * sizeof *f);
            if (i) memcpy(f, files, i * sizeof *f);
            files = f;
        }
    }
    return &files[i];
}
int fs_exists(const char *path) { return map_find(&names, path, strlen(path)) >= 0; }
Data fs_read(const char *path) {
    File *f = file(path, 0);
    if (!f->data.p) die(fmt("cannot read %s", path));
    return f->data;
}
void fs_write(const char *path, const void *p, size_t n) {
    u8 *copy = alloc(n + 1);
    memcpy(copy, p, n);
    *file(path, 1) = (File){ { copy, n }, 0 };
}
Image img_read(const char *path) {
    const Image *m = file(path, 0)->image;
    if (!m) die(fmt("not an image: %s", path));
    return *m;
}
/* The screens and acts arrive linked. */
void link_screens(const char *core, const char *linker) { (void)core, (void)linker; die("no linker here"); }
void link_act(const char *core, const char *linker, const char **roots, const char *raw) {
    (void)core, (void)linker, (void)roots, (void)raw;
    die("no linker here");
}

/* Write every input file of the converters. */
static void restore(Data box, const u8 *rom, size_t rom_bytes) {
    /* All inputs are one recipe each over the ROM, then cut apart. Some files
     * are only in the ROM as run-length streams, so unpack those too. */
    Buf source = {0}, data = {0};
    Data streams = section(box, "streams");
    put(&source, rom, rom_bytes);
    for (size_t i = 0; i < streams.n; i += 4) unrl(rom, rom_bytes, get32(streams.p + i), &source);
    apply(section(box, "inputs.ops"), section(box, "inputs.lit"), source.p, source.n, &data);
    Data idx = section(box, "inputs.idx");
    size_t at = 0;
    for (size_t i = 0; i < idx.n;) {
        const u8 *e = idx.p + i;
        int kind = e[0], mode = e[1], colors = get16(e + 2), w = get16(e + 4), h = get16(e + 6);
        u32 size = get32(e + 8), len = get16(e + 12);
        char *path = alloc(len + 1);
        memcpy(path, e + 14, len);
        i += 14 + len;
        check(at + size <= data.n);
        const u8 *part = data.p + at;
        at += size;
        if (kind == RAW) fs_write(path, part, size);
        else if (kind == JASC) {
            Buf o = {0};
            jasc_text(part, size / 2, mode, &o);
            fs_write(path, o.p, o.n);
        } else if (kind == TABLE) {
            /* A C array that a converter reads out of the decomp's source. */
            Buf o = {0};
            int unit = mode == TABLE_DUSK ? 2 : 1;
            puts_(&o, mode == TABLE_DUSK ? "gUnknown_080E1AF4[0x10] = {" : "gUnknown_080E15C8[][0x20] = {");
            for (u32 k = 0; k < size; k += unit) putf(&o, k ? ", %d" : "%d", unit == 2 ? (int)get16(part + k) : part[k]);
            puts_(&o, mode == TABLE_DUSK ? "};\n" : "\n};\n");
            fs_write(path, o.p, o.n);
        } else {
            Image *m = alloc(sizeof *m);
            *m = img_new(w, h);
            const u8 *tiles = part;
            if (kind == PNG4) {
                m->ncolors = colors;
                for (int c = 0; c < colors; c++) {
                    int v = get16(part + 2*c);
                    for (int k = 0; k < 3; k++) m->pal[3*c + k] = expand(mode, v >> 5*k & 31);
                }
                tiles += 2 * colors;
            } else m->grey = 1;
            for (int ty = 0; ty < h; ty += 8)
                for (int tx = 0; tx < w; tx += 8)
                    for (int y = ty; y < ty + 8; y++)
                        for (int x = tx; x < tx + 8; x += 2, tiles++) {
                            m->pix[y*w + x] = *tiles & 15;
                            m->pix[y*w + x + 1] = *tiles >> 4;
                        }
            if (kind == PNGL)
                for (int k = 0; k < w*h; k++) m->pix[k] = (15 - m->pix[k]) * 17;
            *file(path, 1) = (File){ { 0, 0 }, m };
        }
    }
}

/* The zero-terminated names in a section, one after the other. */
static const char *next_name(Data list, size_t *at) {
    if (*at >= list.n) return 0;
    const char *s = (const char *)list.p + *at;
    *at += strlen(s) + 1;
    return s;
}

/* The data track's 2048 byte sectors. common and region are the unpacked
 * bundle files. Returns the address; build_bytes() the length. */
static size_t track_bytes;
__attribute__((export_name("build_bytes"))) size_t build_bytes(void) { return track_bytes; }

__attribute__((export_name("build")))
const u8 *build(const u8 *common_p, size_t common_n, const u8 *region_p, size_t region_n, const u8 *rom, size_t rom_n) {
    Data common = { common_p, common_n }, region = { region_p, region_n };
    progress("Unpacking graphics and data from your ROM…");
    restore(region, rom, rom_n);
    static const struct { const char *name; void (*run)(void); } steps[] = {
        {"objects", gen_objects}, {0}, {"screens", 0}, {"acts", 0}, {"actors", gen_actors}, {"title", gen_title},
        {"charsel", gen_charsel}, {"coursesel", gen_coursesel}, {"menus", gen_menus}, {"race", gen_race},
        {"scenes", gen_scenes}, {"sfx", gen_sfx} };
    for (int i = 0; i < 12; i++) {
        progress(fmt("Converting for the PC-FX (%d/12)…", i + 1));
        if (i == 1) gen_pack("../../data/sa2/maps/zone_1/act_1/tilemaps", "build/leaf.h");
        else if (i == 2) gen_screens("-", "-");
        else if (i == 3) gen_acts("-", "-");
        else steps[i].run();
    }
    progress("Assembling the program…");
    Buf source = {0}, program = {0}, graphics = {0}, track = {0};
    put(&source, rom, rom_n);
    Data list = section(common, "program_sources");
    size_t at = 0;
    for (const char *name; (name = next_name(list, &at));) {
        Data d = fs_read(name);
        size_t n = strlen(name);
        if (n > 2 && !memcmp(name + n - 2, ".h", 2)) header_arrays((const char *)d.p, &source);
        else put(&source, d.p, d.n);
    }
    apply(section(region, "program.ops"), section(region, "program.lit"), source.p, source.n, &program);
    apply(section(region, "graphics.ops"), section(region, "graphics.lit"), rom, rom_n, &graphics);
    fs_write("build/graphics.bin", graphics.p, graphics.n);
    Data chip = section(common, "chip.bin");
    fs_write("build/chip.bin", chip.p, chip.n);
    Buf joined = {0};
    put(&joined, program.p, program.n);
    list = section(common, "appended");
    at = 0;
    for (const char *name; (name = next_name(list, &at));) {
        Data d = fs_read(name);
        put(&joined, d.p, d.n);
    }
    apply(section(region, "track.ops"), section(region, "track.lit"), joined.p, joined.n, &track);
    char digest[41];
    sha1_hex(track.p, track.n, digest);
    if (memcmp(digest, section(common, "track.sha1").p, 40))
        die("The rebuilt data track does not match the release. Please report this.");
    track_bytes = track.n;
    return track.p;
}

u32 crc32_of(const u8 *, size_t);
void mode1(const u8 *, size_t, u32, u8 *);
size_t flac_decode(const u8 *, size_t, u8 *, size_t);
__attribute__((export_name("crc32"))) u32 js_crc32(const u8 *p, size_t n) { return crc32_of(p, n); }
__attribute__((export_name("mode1"))) void js_mode1(const u8 *d, size_t sectors, u32 first, u8 *o) { mode1(d, sectors, first, o); }
__attribute__((export_name("flac_decode"))) size_t js_flac(const u8 *p, size_t n, u8 *o, size_t cap) { return flac_decode(p, n, o, cap); }
