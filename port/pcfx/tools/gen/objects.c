/* The European object manifest in original animation command order, and the
 * frame codecs shared by the sprite converters. */
#include "gen.h"

/* These animations keep all their square frames in one tall PNG. */
static const int STRIPS[] = { 707, 714, 727, 848, 853, 854, 882 };

/* 16x16 pieces, the four planes of each together. Bit 15 is leftmost. */
static void patterns(const Image *m, int top, int h, Buf *o) {
    int w = m->w, pw = (w + 15) & ~15, ph = (h + 15) & ~15;
    for (int y = 0; y < ph; y += 16)
        for (int x = 0; x < pw; x += 16) {
            u8 piece[128] = {0};
            for (int row = 0; row < 16 && y + row < h; row++)
                for (int col = 0; col < 16 && x + col < w; col++) {
                    int v = m->pix[(top + y + row) * w + x + col];
                    for (int plane = 0; plane < 4; plane++)
                        if (v & 1 << plane) piece[plane*32 + row*2 + (col < 8)] |= 0x80 >> (col & 7);
                }
            put(o, piece, 128);
        }
}

void gen_objects(void) {
    Data inc = fs_read("../../graphics/sa2/obj_tiles_4bpp.inc");
    const char *s = (const char *)inc.p, *end = find(s, ".if ENABLE_DECOMP_CREDITS");
    if (!end) end = s + inc.n;
    Buf archive = {0}, directory = {0};
    u32 tile = 0, previous = -1u;
    int count = 0;
    const char *at;
    while ((at = find(s, ".incbin \"")) && at < end) {
        const char *name = at + 9, *close = skip_past(name, "\"") - 1;
        s = close;
        const char *dot = close;
        while (*dot != '.') dot--;
        char *path = alloc(dot - name + 16);
        memcpy(path, "../../", 6);
        memcpy(path + 6, name, dot - name);
        memcpy(path + 6 + (dot - name), ".png", 5);
        const char *a = skip_past(path, "/anim_");
        u32 anim = parse_int(&a);
        Image m = img_read(path);
        check(!(m.w % 8 || m.h % 8));
        int step = m.h;
        for (unsigned i = 0; i < sizeof STRIPS / sizeof *STRIPS; i++)
            if (STRIPS[i] == (int)anim) step = m.w;
        check(!(m.h % step));
        for (int y = 0; y < m.h; y += step) {
            if (anim != previous) align(&archive, 2048), previous = anim;
            Buf data = {0};
            patterns(&m, y, step, &data);
            put32(&directory, tile), put32(&directory, archive.n), put32(&directory, data.n);
            put16(&directory, anim), put16(&directory, m.w), put16(&directory, step), put16(&directory, 0);
            for (int i = 0; i < 48; i += 3) put16(&archive, color(m.pal[i], m.pal[i+1], m.pal[i+2]));
            put(&archive, data.p, data.n);
            tile += m.w * step / 64, count++;
        }
    }
    check(tile * 32 == 0x579460 && count == 7515);
    say("%d VDC frames in %u bytes", count, (unsigned)archive.n);
    align(&archive, 2048);
    out("build/objects.bin", &archive);
    out("build/objects.idx", &directory);
}

u8 *cell_pixels(const u8 *cells, int w, int h) {
    int cols = (w + 15) / 16, rows = (h + 15) / 16;
    u8 *image = alloc((size_t)rows * cols * 256);
    for (int r = 0; r < rows; r++)
        for (int c = 0; c < cols; c++) {
            const u8 *cell = cells + (r * cols + c) * 128;
            for (int plane = 0; plane < 4; plane++)
                for (int y = 0; y < 16; y++) {
                    int bits = get16(cell + plane*32 + y*2);
                    u8 *o = image + (r*16 + y) * cols*16 + c*16;
                    for (int x = 0; x < 16; x++) o[x] |= (bits >> (15 - x) & 1) << plane;
                }
        }
    return image;
}

int encode_vdc_pieces(const u8 *buf, int w, int h, int empty, Cell **cells) {
    int pw = (w + 15) & ~15, ph = (h + 15) & ~15, n = 0;
    Cell *r = alloc((size_t)(pw / 16) * (ph / 16) * sizeof *r);
    for (int by = 0; by < ph; by += 16)
        for (int bx = 0; bx < pw; bx += 16) {
            Cell *c = &r[n];
            memset(c, 0, sizeof *c);
            c->x = bx, c->y = by;
            int nonzero = 0;
            for (int row = 0; row < 16 && by + row < h; row++)
                for (int col = 0; col < 16 && bx + col < w; col++) {
                    int v = buf[(by + row) * w + bx + col];
                    if (!v) continue;
                    nonzero = 1;
                    for (int plane = 0; plane < 4; plane++)
                        if (v & 1 << plane) c->data[plane*32 + row*2 + (col < 8)] |= 0x80 >> (col & 7);
                }
            if (nonzero || empty) n++;
        }
    *cells = r;
    return n;
}
