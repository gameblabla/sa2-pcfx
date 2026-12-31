/* The native front end: files are files, and the linker makes the images. */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <zlib.h>
#include "host.h"

void *alloc(size_t n) {
    static u8 *at, *end;
    n = (n + 15) & ~(size_t)15;
    if (n > (size_t)(end - at)) {
        size_t chunk = n > (16 << 20) ? n : 16 << 20;
        u8 *p = calloc(chunk, 1);
        if (!p) die("out of memory");
        if (n >= (1 << 20)) return p;
        at = p, end = p + chunk;
    }
    u8 *r = at;
    at += n;
    return r;
}
void die(const char *msg) { fprintf(stderr, "pcfxgen: %s\n", msg); exit(1); }
void host_say(const char *s) { puts(s); }

static int recording;
static Map reads, writes;
void host_record(int on) { recording = on; }
const Map *host_reads(void) { return &reads; }
const Map *host_writes(void) { return &writes; }
static void note(Map *m, const char *path) {
    if (recording) map_add(m, path, strlen(path), 0);
}

int fs_exists(const char *path) { struct stat s; return !stat(path, &s); }

static Data slurp(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) die(fmt("cannot read %s", path));
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    rewind(f);
    u8 *p = alloc(n + 1);
    if (fread(p, 1, n, f) != (size_t)n) die(fmt("cannot read %s", path));
    fclose(f);
    return (Data){ p, n };
}
Data host_read(const char *path) { return slurp(path); }
/* The web builder has no C preprocessor, so its inputs come preprocessed. */
Data fs_read(const char *path) {
    note(&reads, path);
    Data d = slurp(path);
    size_t n = strlen(path);
    if (n < 4 || memcmp(path + n - 4, ".inc", 4) || !find((const char *)d.p, "#if")) return d;
    FILE *f = popen(fmt("cpp -P -DEUROPE '%s'", path), "r");
    Buf o = {0};
    char chunk[4096];
    for (size_t k; f && (k = fread(chunk, 1, sizeof chunk, f));) put(&o, chunk, k);
    if (!f || pclose(f)) die(fmt("cannot preprocess %s", path));
    put8(&o, 0);
    return (Data){ o.p, o.n - 1 };
}
void fs_write(const char *path, const void *p, size_t n) {
    note(&writes, path);
    FILE *f = fopen(path, "wb");
    if (!f || fwrite(p, 1, n, f) != n || fclose(f)) die(fmt("cannot write %s", path));
}

static u32 be32(const u8 *p) { return (u32)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

/* Indexed and grey PNGs of 1, 2, 4 or 8 bits. */
Image img_read(const char *path) {
    note(&reads, path);
    Data d = slurp(path);
    if (d.n < 8 || memcmp(d.p, "\x89PNG\r\n\x1a\n", 8)) die(fmt("not a PNG: %s", path));
    Image m = {0};
    Buf idat = {0};
    int depth = 0, type = 0;
    for (size_t at = 8; at + 12 <= d.n;) {
        u32 n = be32(d.p + at);
        const u8 *body = d.p + at + 8, *tag = d.p + at + 4;
        if (!memcmp(tag, "IHDR", 4)) {
            m.w = be32(body), m.h = be32(body + 4), depth = body[8], type = body[9];
            if ((type != 0 && type != 3) || depth > 8 || body[12]) die(fmt("unhandled PNG: %s", path));
        } else if (!memcmp(tag, "PLTE", 4)) m.ncolors = n / 3, memcpy(m.pal, body, n);
        else if (!memcmp(tag, "IDAT", 4)) put(&idat, body, n);
        at += 12 + n;
    }
    m.grey = type == 0;
    size_t stride = ((size_t)m.w * depth + 7) / 8;
    uLongf size = (stride + 1) * m.h;
    u8 *raw = alloc(size);
    if (uncompress(raw, &size, idat.p, idat.n) != Z_OK) die(fmt("bad PNG: %s", path));
    m.pix = alloc((size_t)m.w * m.h);
    u8 *prior = alloc(stride);
    for (int y = 0; y < m.h; y++) {
        u8 *row = raw + y * (stride + 1) + 1;
        int filter = row[-1];
        for (size_t x = 0; x < stride; x++) {
            int a = x ? row[x-1] : 0, b = prior[x], c = x ? prior[x-1] : 0, add = 0;
            if (filter == 1) add = a;
            else if (filter == 2) add = b;
            else if (filter == 3) add = (a + b) / 2;
            else if (filter == 4) {
                int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
                add = pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
            }
            row[x] += add;
        }
        memcpy(prior, row, stride);
        for (int x = 0; x < m.w; x++) {
            int v = row[x * depth / 8] >> (8 - depth - x * depth % 8) & ((1 << depth) - 1);
            m.pix[y*m.w + x] = m.grey ? v * 255 / ((1 << depth) - 1) : v;
        }
    }
    return m;
}

static void run(const char *command) {
    if (system(command)) die(fmt("failed: %s", command));
}
void link_screens(const char *core, const char *linker) {
    static const char script[] = "SECTIONS { .screens 0 : { *(.rodata*) } }";
    fs_write("build/screens.ld", script, sizeof script - 1);
    run(fmt("'%s' --gc-sections --oformat=binary -u _gDiscTilemaps -u _sZoneLoadingCharacterColors "
            "-u _sWavesBrightnessPalette -u _Tiles_AnimTiles_spotlight_snow -T build/screens.ld '%s' "
            "-o build/screens.raw -Map build/screens.map", linker, core));
}
void link_act(const char *core, const char *linker, const char **roots, const char *raw) {
    Buf script = {0}, args = {0};
    puts_(&script, "SECTIONS {\n    .act 1736704 : { ");
    for (int i = 0; i < 8; i++)
        if (i < 4 && roots[i]) putf(&script, "LONG(_%s) ", roots[i]), putf(&args, " --undefined=_%s", roots[i]);
        else puts_(&script, "LONG(0) ");
    puts_(&script, "LONG(0) LONG(0) *(.rodata*) . = ALIGN(2048); }\n"
                   "    ASSERT(SIZEOF(.act) <= 344064, \"act exceeds RAM\")\n}\n");
    fs_write("build/act.ld", script.p, script.n);
    put8(&args, 0);
    run(fmt("'%s' --gc-sections --oformat=binary -T build/act.ld %s '%s' -o build/act.bin", linker, (char *)args.p, core));
    Data d = slurp("build/act.bin");
    fs_write(raw, d.p, d.n);
}

int main(int argc, char **argv) {
    const char *step = argc > 1 ? argv[1] : "";
    const char *a = argc > 2 ? argv[2] : "-", *b = argc > 3 ? argv[3] : "-";
#define IS(s) (strlen(step) == sizeof s - 1 && !memcmp(step, s, sizeof s - 1))
    if (IS("site")) return make_site(argc - 2, argv + 2);
    else if (IS("objects")) gen_objects();
    else if (IS("pack")) gen_pack(a, b);
    else if (IS("screens")) gen_screens(a, b);
    else if (IS("acts")) gen_acts(a, b);
    else if (IS("actors")) gen_actors();
    else if (IS("title")) gen_title();
    else if (IS("charsel")) gen_charsel();
    else if (IS("coursesel")) gen_coursesel();
    else if (IS("menus")) gen_menus();
    else if (IS("race")) gen_race();
    else if (IS("scenes")) gen_scenes();
    else if (IS("sfx")) gen_sfx();
    else die("usage: pcfxgen STEP [ARGS]");
    return 0;
}
