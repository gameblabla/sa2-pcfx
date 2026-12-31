/* Time Attack, Multiplayer Mode Select and Options sprites, and the boot
 * screens, into build/menus.bin. */
#include "sheet.h"

#define WEDGE_STEPS 17 /* The last one covers the whole screen, for the fade in. */
#define PI 3.14159265358979323846

typedef struct { const char *name; int anims[80]; int n, options, lobby, wedge; } Spec;

/* The GBA cuts these backdrops with a window that sweeps into place, computed
 * line by line. Here every step of the sweep is a ready-made KING map. */
static int slope(int top, int n) {
    double a = (top ? 320 - n*20 : 700 + n*20) * PI / 512;
    /* Same rounding as ScreenMask_Right_Origin*(). */
    return (int)((double)(((int)m_round(m_cos(a)*16384) * 15) >> 2) / ((int)m_round(m_sin(a)*16384) >> 6));
}

static void wedge_maps(int top, Buf *o) {
    Map tiles = {0};
    Buf bats = {0};
    u8 zero[32] = {0};
    map_add(&tiles, zero, 32, 0);
    for (int step = 0; step < WEDGE_STEPS; step++) {
        int edges[256];
        if (step == WEDGE_STEPS - 1)
            for (int i = 0; i < 240; i++) edges[i] = 256;
        else {
            /* The 240x160 picture sits at 8,40. Carry its final edge on to the
             * end of the taller screen, and turn the others around that point. */
            int way = top ? 1 : -1, pivot = 108*256 - way*40*slope(top, 0), k = slope(top, step);
            for (int i = 0; i < 240; i++) {
                int line = top ? i + 1 : 240 - i;
                edges[i] = imin(256, imax(0, (pivot + way*k*line) >> 8));
            }
        }
        for (int i = 240; i < 256; i++) edges[i] = edges[239];
        for (int y0 = 0; y0 < 256; y0 += 8)
            for (int left = 0; left < 256; left += 8) {
                u8 tile[32];
                int n = 0;
                for (int y = y0; y < y0 + 8; y++)
                    for (int start = left; start < left + 8; start += 4) {
                        int word = 0;
                        for (int x = start; x < start + 4; x++) word = word << 4 | (x < edges[y]);
                        set16(tile + n, word), n += 2;
                    }
                put16(&bats, map_add(&tiles, tile, 32, 0));
            }
    }
    put(o, bats.p, bats.n);
    for (int i = 0; i < tiles.n; i++) put(o, tiles.e[i].key, 32);
}

/* VDC1 draws values and cursors in front of the wide VDC0 rows. */
static int menu_layers(int anim, int frame, int width, int options) {
    int row = anim == 956 || (anim >= 975 && anim <= 979);
    int back = row || (anim == 953 && frame < 6) || (anim == 954 && (frame == 0 || frame == 7))
        || ((anim == 957 || (anim >= 1005 && anim <= 1009)) && frame < 4) || anim == 969 || anim == 972 || anim == 974;
    int idle = row ? 15 : options && (back || width == 64) ? 14 : 0;
    return back << 7 | idle;
}

static Image art(int anim, int frame) {
    return img_read(fmt("../../graphics/sa2/obj_tiles/4bpp/anim_%s%d/f%s%d.png",
                        anim < 1000 ? "0" : "", anim, frame < 10 ? "00" : frame < 100 ? "0" : "", frame));
}

/* 16x16 pieces of a whole image, empty ones included. */
static const u8 *patterns_of(const Image *m) {
    Cell *cells;
    int n = encode_vdc_pieces(m->pix, m->w, m->h, 1, &cells);
    u8 *o = alloc(n * 128);
    for (int i = 0; i < n; i++) memcpy(o + 128*i, cells[i].data, 128);
    return o;
}

static const Record *first_record(const Objects *o, int anim) {
    for (int i = 0; i < o->n; i++)
        if (o->r[i].anim == anim) return &o->r[i];
    die("no such animation");
}

/* Animation 9 variant 3 and its counterparts only show these frames. */
static const int LOBBY_FRAMES[][3] = { {9,24,32}, {100,33,45}, {191,33,44}, {282,24,32}, {373,35,46} };

static void add_sheet(Sheet *s, int anim, int var, u32 off, int w, int h, const u8 *image,
                      const Objects *o, Map *palettes) {
    *s = (Sheet){ anim, var, w, h, map_add(palettes, o->archive + off, 32, 0), 0, 0, 0 };
    cut(s, image, 0, 1);
}

static int menu_images(const Objects *o, int anim, int options, Map *palettes, Sheet *s) {
    int n = 0;
    if (anim == 969) {
        /* Extend the title disc through the PC-FX margins. Continue the lower
         * arc to the left and reflect the right rim above its center. */
        Image source = art(969, 0), disc = img_new(104, 104);
        img_paste(&disc, &source, 8, 40);
        for (int x = 0; x < 8; x++)
            for (int y = 40; y < 104; y++) disc.pix[y*104 + x] = disc.pix[imin(103, y + (9-x)/2)*104 + 8];
        for (int y = 0; y < 40; y++) memcpy(disc.pix + y*104, disc.pix + imax(40, 64 - y)*104, 104);
        add_sheet(s, anim, 0, first_record(o, anim)->off, 104, 104, patterns_of(&disc), o, palettes);
        return 1;
    }
    if (anim == 974) {
        /* GBA rotates one padded 40x40 quadrant about its bottom right. Bake
         * the full speaker and beat sizes for the VDC. */
        Image source = art(974, 0), quarter = img_crop(&source, 0, 0, 40, 40), circle = img_new(80, 80);
        static const int at[4][2] = { {0,0}, {40,0}, {40,40}, {0,40} };
        for (int turn = 0; turn < 4; turn++) {
            Image r = img_new(40, 40);
            for (int y = 0; y < 40; y++)
                for (int x = 0; x < 40; x++) r.pix[y*40 + x] = quarter.pix[y*40 + x]; /* clockwise */
            for (int t = 0; t < turn; t++) {
                Image q = img_new(40, 40);
                for (int y = 0; y < 40; y++)
                    for (int x = 0; x < 40; x++) q.pix[y*40 + x] = r.pix[(39-x)*40 + y];
                r = q;
            }
            img_paste(&circle, &r, at[turn][0], at[turn][1]);
        }
        u32 off = first_record(o, anim)->off;
        for (int f = 0; f < 3; f++) {
            int size = 80 + 8*f;
            Image big = img_new(size, size);
            double step = 80.0 / size, yo = step * 0.5;
            for (int y = 0; y < size; y++, yo += step) {
                double xo = step * 0.5;
                for (int x = 0; x < size; x++, xo += step) big.pix[y*size + x] = circle.pix[(int)yo*80 + (int)xo];
            }
            add_sheet(&s[n++], anim, f, off, size, size, patterns_of(&big), o, palettes);
        }
        return n;
    }
    int frame = -1;
    for (int i = 0; i < o->n; i++) {
        const Record *r = &o->r[i];
        if (r->anim != anim) continue;
        frame++;
        if (options && anim == 1119 && !(frame >= 16 && frame <= 25)) continue;
        int skip = 0;
        for (int l = 0; l < 5; l++)
            if (LOBBY_FRAMES[l][0] == anim && !(frame >= LOBBY_FRAMES[l][1] && frame < LOBBY_FRAMES[l][2])) skip = 1;
        if (skip) continue;
        add_sheet(&s[n++], anim, frame, r->off, r->w, r->h, o->archive + r->off + 32, o, palettes);
    }
    return n;
}

static void idle_row_palette(int number, u16 *c) {
    /* Increase idle label contrast on the blue checks. */
    pal_colors(fmt("../../graphics/sa2/obj_palettes/pal_%d.pal", number), 0, 16, c);
    c[6] = color(8, 32, 64), c[7] = color(12, 44, 76);
    c[15] = number == 698 ? color(104, 211, 228) : color(80, 181, 208);
}

static void pack_menu(const Objects *o, const Spec *spec, Buf *blob, int *nframes, int *npieces,
                      int *desc_bytes, int *pat_bytes, int *npats) {
    Map palettes = {0};
    Sheet *s = alloc(1024 * sizeof *s);
    int n = 0;
    for (int a = 0; a < spec->n; a++) {
        n += menu_images(o, spec->anims[a], spec->options, &palettes, s + n);
        check(n < 900);
    }
    Patterns t = {0};
    arrange(&t, s, n);
    check(t.n <= 1020 && palettes.n <= 16);
    Buf frames = {0}, pieces = {0};
    int count = 0;
    for (int i = 0; i < n; i++) {
        int first = count;
        for (int k = 0; k < s[i].count; k++) {
            const Item *it = &s[i].items[k];
            piece(&pieces, slot(&t, it), it->x, it->y, it->kind), count++;
        }
        put16(&frames, s[i].anim), put16(&frames, s[i].key), put16(&frames, s[i].w), put16(&frames, s[i].h);
        put16(&frames, first), put16(&frames, count - first), put8(&frames, s[i].pal);
        put8(&frames, menu_layers(s[i].anim, s[i].key, s[i].w, spec->options));
    }
    for (int i = 0; i < palettes.n; i++) put(blob, palettes.e[i].key, 32);
    if (spec->options) {
        /* Animation 964 supplies two idle palettes without graphics. */
        check(palettes.n <= 14);
        zeros(blob, 14*32 - blob->n);
        for (int number = 698; number <= 699; number++) {
            u16 c[16];
            idle_row_palette(number, c);
            for (int i = 0; i < 16; i++) put16(blob, c[i]);
        }
    } else if (spec->lobby) {
        /* Choices that are not selected use a second palette. */
        check(palettes.n <= 15);
        u16 c[16];
        pal_colors("../../graphics/sa2/obj_palettes/pal_711.pal", 0, 16, c);
        zeros(blob, 15*32 - blob->n);
        for (int i = 0; i < 16; i++) put16(blob, c[i]);
    }
    zeros(blob, 512 - blob->n);
    Buf desc = {0};
    put32(&desc, n), put32(&desc, count), put32(&desc, t.n*128), put32(&desc, 0);
    put(&desc, frames.p, frames.n);
    put(&desc, pieces.p, pieces.n);
    align(&desc, 4);
    check(desc.n <= 16384);
    put(blob, desc.p, desc.n);
    put(blob, t.pats.p, t.pats.n);
    align(blob, 2048);
    *nframes = n, *npieces = count, *desc_bytes = desc.n, *pat_bytes = t.pats.n, *npats = t.n;
}

/* The one color of a backdrop that the GBA draws as a tilemap. */
static int screen_by_name(const char *name) {
    const char *h = (const char *)fs_read("build/screens.h").p, *at = skip_past(h, fmt(" }, /* %s */", name));
    while (*at != '{') at--;
    at++;
    return parse_int(&at);
}
static int solid_color(const char *name) {
    const u8 *d = fs_read("build/screens.bin").p + screen_by_name(name)*2048;
    int w = get32(d), h = get32(d+4), size = get32(d+12), used = -1;
    const u8 *tiles = d + 544 + w*h*2;
    for (int i = 0; i < w*h; i++) {
        int entry = get16(d + 544 + 2*i);
        for (int k = 0; k < 32 && (entry & 0xfff)*32 + k < size; k++) {
            int byte = tiles[(entry & 0xfff)*32 + k];
            for (int p = 0; p < 2; p++) {
                int c = get16(d + 32 + 2*((entry >> 12)*16 + (p ? byte >> 4 : byte & 15)));
                check(used < 0 || used == c);
                used = c;
            }
        }
    }
    return used;
}

/* Letters cut from the decomp's English Options art: anim, frame, left, right. */
typedef struct { char c; int anim, frame, left, right; } Glyph;
static const Glyph TITLE_GLYPHS[] = {
    {'A',995,0,111,122}, {'C',995,0,51,61}, {'D',985,2,121,131}, {'E',995,0,17,26}, {'I',1020,2,19,23},
    {'M',1020,2,24,36}, {'S',995,0,5,16}, {'T',995,0,62,74}, {'U',987,3,84,95}, {'V',987,3,60,71} };
static const Glyph ROW_GLYPHS[] = {
    {'A',975,0,28,38}, {'B',975,4,9,18}, {'C',975,4,74,84}, {'D',975,0,74,84}, {'E',975,0,48,58},
    {'F',975,4,105,113}, {'H',976,5,140,150}, {'I',975,4,114,117}, {'L',975,0,19,28}, {'M',975,2,22,32},
    {'N',975,4,94,104}, {'O',975,4,84,94}, {'P',975,0,9,18}, {'R',975,0,58,68}, {'T',975,6,65,75},
    {'U',975,4,19,29}, {'Y',975,0,38,48} };
/* SA2 never writes these in this lettering. Same strokes and shading. */
static const struct { char c; const char *rows[10]; } ROW_DRAWN[] = {
    {'G', {"..777777..", ".76666667.", "766a..a667", "766.......", "766..7777.",
           "766..6666.", "766....667", "766a..a667", ".76666667.", "..e9999e.."}},
    {'W', {"977....779", "c66....66c", ".66....66.", ".66.77.66.", ".66.66.66.",
           ".66.66.66.", ".66666666.", ".666aa666.", "c66a..a66c", "c9e....e9c"}},
    {'.', {"", "", "", "", "", "", "", "77", "66", "ee"}},
    {'X', {"977c..c779", "c667bb766c", ".a667766a.", "..a6666a..", "...7667...",
           "...7667...", "..a6666a..", ".a667766a.", "c667bb766c", "c99e..e99c"}},
    {'-', {"", "", "", "", "777777", "666666"}},
};
static const Glyph *glyph_of(const Glyph *g, int n, char c) {
    for (int i = 0; i < n; i++)
        if (g[i].c == c) return &g[i];
    die("no glyph");
}
static int hex(char c) { return c <= '9' ? c - '0' : c - 'a' + 10; }

typedef struct { Image m; u16 checks[16]; } Screen;
#define PX(m, x, y) (m).pix[(y)*(m).w + (x)]

/* The Options screen as PcfxMenuEnter lays it out. Colors 8-15 of one bank. */
static Screen options_backdrop(void) {
    const u8 *d = fs_read("build/screens.bin").p + screen_by_name("_options_bg0")*2048;
    int w = get32(d), h = get32(d+4);
    for (int i = 0; i < w*h; i++) check(get16(d + 544 + 2*i) >> 12 == 14);
    Screen s;
    s.m = img_new(256, 240);
    for (int y = 0; y < 240; y++) {
        int row = y/8 - 5;
        row += row < 0 ? 12 : row >= h ? -12 : 0;
        for (int x = 0; x < 256; x++) {
            int entry = get16(d + 544 + 2*(row*w + imin(imax(x/8 - 1, 0), w - 1)));
            int word = get16(d + 544 + w*h*2 + (entry & 4095)*32 + y%8*4 + x%8/4*2);
            PX(s.m, x, y) = word >> (12 - x%4*4) & 15;
        }
    }
    for (int i = 0; i < 16; i++) s.checks[i] = get16(d + 32 + 14*32 + 2*i);
    return s;
}

/* Orange letters with the outline of the OPTIONS heading, on its white band. */
static void draw_title(Image *screen, const char *text, int x, int y) {
    static u8 core[34][260], outline[34][260], edge[34][260];
    memset(core, 0, sizeof core), memset(outline, 0, sizeof outline), memset(edge, 0, sizeof edge);
    int y0 = y - 4;
    for (; *text; text++) {
        if (*text == ' ') { x += 7; continue; }
        const Glyph *g = glyph_of(TITLE_GLYPHS, 10, *text);
        Image a = art(g->anim, g->frame);
        for (int gy = 0; gy < 16; gy++)
            for (int gx = g->left; gx < g->right; gx++) {
                int pixel = PX(a, gx, gy);
                if (pixel >= 6 && pixel <= 10) {
                    PX(*screen, x + gx - g->left, y + gy) = pixel - 4;
                    core[y + gy - y0][x + gx - g->left] = 1;
                }
            }
        x += g->right - g->left + 2;
    }
    for (int j = 0; j < 34; j++)
        for (int i = 0; i < 260; i++)
            if (core[j][i])
                for (int b = -1; b <= 1; b++)
                    for (int a = -1; a <= 1; a++)
                        if (!core[j+b][i+a]) outline[j+b][i+a] = 1;
    for (int j = 0; j < 34; j++)
        for (int i = 0; i < 260; i++)
            if (outline[j][i]) {
                static const int d[4][2] = { {-1,0}, {1,0}, {0,-1}, {0,1} };
                for (int k = 0; k < 4; k++) {
                    int a = i + d[k][0], b = j + d[k][1];
                    if (!core[b][a] && !outline[b][a]) edge[b][a] = 1;
                }
            }
    for (int pass = 0; pass < 2; pass++)
        for (int j = 0; j < 34; j++)
            for (int i = 0; i < 260; i++)
                if ((pass ? edge : outline)[j][i]) {
                    /* Everything around the heading must be the band. */
                    check(PX(*screen, i, j + y0) == 15);
                    PX(*screen, i, j + y0) = pass ? 7 : 1;
                }
}

/* A 200 pixel Options bar. Color 15 is the bar and 6-14 the lettering. */
static void draw_row(Image *screen, const char *text, int top, int center) {
    for (int y = top + 2; y < top + 14; y++)
        for (int x = 40; x < 240; x++) PX(*screen, x, y) = 15;
    int x = 49;
    if (center) {
        int sum = 0;
        for (const char *c = text; *c; c++) {
            int width = 6;
            if (*c != ' ') {
                int drawn = 0;
                for (int i = 0; i < 5; i++)
                    if (ROW_DRAWN[i].c == *c) {
                        const char *last = "";
                        for (int r = 0; r < 10 && ROW_DRAWN[i].rows[r]; r++) last = ROW_DRAWN[i].rows[r];
                        width = strlen(last), drawn = 1;
                    }
                if (!drawn) {
                    const Glyph *g = glyph_of(ROW_GLYPHS, 17, *c);
                    width = g->right - g->left + (*c == 'I');
                }
            }
            sum += width;
        }
        x = 140 - sum / 2;
    }
    for (const char *c = text; *c; c++) {
        if (*c == ' ') { x += 6; continue; }
        int width = 0, drawn = -1;
        for (int i = 0; i < 5; i++)
            if (ROW_DRAWN[i].c == *c) drawn = i;
        if (drawn >= 0) {
            for (int r = 0; r < 10 && ROW_DRAWN[drawn].rows[r]; r++) {
                const char *row = ROW_DRAWN[drawn].rows[r];
                width = imax(width, strlen(row));
                for (int i = 0; row[i]; i++)
                    if (row[i] != '.') PX(*screen, x + i, top + r + 3) = hex(row[i]);
            }
        } else {
            const Glyph *g = glyph_of(ROW_GLYPHS, 17, *c);
            Image a = art(g->anim, g->frame);
            width = g->right - g->left;
            for (int gy = 3; gy < 13; gy++)
                for (int gx = 0; gx < width; gx++) PX(*screen, x + gx, top + gy) = PX(a, g->left + gx, gy);
        }
        x += width + (*c == 'I' || *c == 'X' || *c == '-'); /* The narrow cuts carry no side bearing. */
    }
}

/* One BAT palette for each part. The two rows trade palettes for the highlight. */
#define ROW_BANK 1
#define PROMPT_BANK 3
#define BOOT_BANKS 4
#define ROW_TOP 80
#define PROMPT_TOP 136

static void plane(const Image *screen, const int *banks, const u16 *palette, int colors, Buf *o) {
    Map tiles = {0};
    for (int i = 0; i < colors; i++) put16(o, palette[i]);
    for (int y = 0; y < 240; y += 8)
        for (int x = 0; x < 256; x += 8) {
            u8 tile[32];
            for (int r = 0; r < 8; r++)
                for (int half = 0; half < 2; half++) {
                    int word = 0;
                    for (int j = 0; j < 4; j++) word += PX(*screen, x + half*4 + j, y + r) << (12 - 4*j);
                    set16(tile + r*4 + half*2, word);
                }
            put16(o, banks[y/8] << 12 | map_add(&tiles, tile, 32, 0));
        }
    for (int i = 0; i < tiles.n; i++) put(o, tiles.e[i].key, 32);
}

static int art_color(const Image *a, int i) { return color(a->pal[i*3], a->pal[i*3+1], a->pal[i*3+2]); }

/* A boot choice in the style of the Options menu, on one KING plane. */
static void boot_screen(const char *title, const char *const rows[2], Buf *o) {
    Screen s = options_backdrop();
    Image *screen = &s.m;
    int banks[30] = {0};
    draw_title(screen, title, 20, 48);
    /* Four check colors make room for the lettering below the band. */
    for (int y = ROW_TOP - 8; y < 240; y++)
        for (int x = 0; x < 256; x++) {
            int pixel = PX(*screen, x, y);
            check(pixel >= 8 && pixel <= 11);
            PX(*screen, x, y) = pixel - 7;
        }
    for (int i = 0; i < 2; i++) {
        int top = ROW_TOP + 16*i;
        draw_row(screen, rows[i], top, 0);
        banks[top/8] = banks[top/8 + 1] = ROW_BANK + i;
    }
    /* A:OK, with the PC-FX button's name in the circle. */
    Image ok = art(1010, 0), prompt = img_crop(&ok, 0, 0, 33, 17);
    static const char *circle[] = { "1111", "ffff", "1ff1", "1ff1", "ffff", "1111" };
    for (int y = 0; y < 6; y++)
        for (int x = 0; x < 4; x++) PX(prompt, x + 3, y + 8) = hex(circle[y][x]);
    /* Drop the yellow fringe around the circle. */
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 10; x++) {
            int v = PX(prompt, x, y);
            if (v == 6 || v == 7 || v == 8 || v == 12 || v == 13 || v == 14) PX(prompt, x, y) = 0;
        }
    /* The original strokes are teal with a yellow fringe, which fades into the
     * checks. Fill them with its yellow and outline them like the headings. */
    for (int y = 0; y < 16; y++)
        for (int x = 10; x < 33; x++) {
            int v = PX(prompt, x, y);
            PX(prompt, x, y) = v == 9 || v == 6 ? 12 : v == 7 ? 8 : 0;
        }
    /* Without the shading the small K looks like an H. */
    static const char *k[] = { "cc..cc.", "cc.cc..", "cccc...", "ccc....", "ccc....", "cccc...", "cc.cc..", "cc..cc." };
    for (int y = 0; y < 8; y++)
        for (int x = 0; x < 7; x++) PX(prompt, x + 25, y + 8) = k[y][x] == 'c' ? 12 : 0;
    u8 lit[17][33] = {{0}}, ring[18][34] = {{0}};
    for (int y = 0; y < 16; y++)
        for (int x = 10; x < 33; x++) lit[y][x] = PX(prompt, x, y) != 0;
    for (int y = 0; y < 16; y++)
        for (int x = 10; x < 33; x++)
            if (lit[y][x])
                for (int dy = -1; dy <= 1; dy++)
                    for (int dx = -1; dx <= 1; dx++) ring[y+dy+1][x+dx] = 1;
    for (int y = 0; y < 17; y++)
        for (int x = 10; x < 33; x++)
            if (ring[y+1][x] && !lit[y][x]) PX(prompt, x, y) = 1;
    int present[256] = {0}, used[16], nused = 0;
    for (int i = 0; i < 33*17; i++) present[prompt.pix[i]] = 1;
    for (int i = 1; i < 256; i++)
        if (present[i]) check(nused < 11), used[nused++] = i;
    for (int y = 0; y < 17; y++)
        for (int x = 0; x < 33; x++) {
            int v = PX(prompt, x, y);
            if (!v) continue;
            int at = 0;
            while (used[at] != v) at++;
            PX(*screen, 112 + x, PROMPT_TOP + y) = 5 + at;
        }
    for (int i = 0; i < 3; i++) banks[PROMPT_TOP/8 + i] = PROMPT_BANK;
    for (int y = ROW_TOP/8 - 1; y < 30; y++)
        if (!banks[y]) banks[y] = PROMPT_BANK;
    Image heading = art(995, 0), bar = art(975, 0);
    /* Entry 0 is also the backdrop: black while the layers are off. */
    u16 p[64] = {0};
    p[0] = 0x0088, p[1] = art_color(&heading, 1);
    for (int i = 6; i <= 10; i++) p[i - 4] = art_color(&heading, i);
    p[7] = art_color(&heading, 4);
    for (int i = 0; i < 8; i++) p[8 + i] = s.checks[8 + i];
    u16 idle[16];
    idle_row_palette(698, idle);
    for (int bank = 1; bank < 4; bank++)
        for (int i = 0; i < 4; i++) p[bank*16 + 1 + i] = s.checks[8 + i];
    for (int i = 6; i <= 15; i++) p[16 + i] = art_color(&bar, i), p[32 + i] = idle[i];
    for (int i = 0; i < nused; i++) p[48 + 5 + i] = art_color(&prompt, used[i]);
    plane(screen, banks, p, BOOT_BANKS*16, o);
}

/* One bar on the Options backdrop, for the reads before the opening. */
static int loading_screen(Buf *o) {
    Screen s = options_backdrop();
    Image *screen = &s.m;
    int banks[30] = {0}, top = 112;
    for (int y = 0; y < 240; y++)
        for (int x = 0; x < 256; x++) {
            /* No heading here: the checks repeat every 48 lines and cover its band. */
            int pixel = PX(*screen, x, y), sy = y;
            while (pixel < 8 || pixel > 11) sy += 48, check(sy < 240), pixel = PX(*screen, x, sy);
            PX(*screen, x, y) = pixel - 7;
        }
    draw_row(screen, "NOW LOADING...", top, 1);
    banks[top/8] = banks[top/8 + 1] = 1;
    Image bar = art(975, 0);
    /* Entry 0 is also the backdrop: black, where an empty word would be green. */
    u16 p[32] = {0};
    p[0] = 0x0088;
    for (int i = 0; i < 4; i++) p[1 + i] = p[17 + i] = s.checks[8 + i];
    for (int i = 6; i <= 15; i++) p[16 + i] = art_color(&bar, i);
    plane(screen, banks, p, 32, o);
    return 32;
}

static void range(Spec *s, int lo, int hi, int step) {
    for (int i = lo; i < hi; i += step) s->anims[s->n++] = i;
}
static void list(Spec *s, const int *v, int n) {
    for (int i = 0; i < n; i++) s->anims[s->n++] = v[i];
}
#define LIST(s, ...) list(s, (const int[]){ __VA_ARGS__ }, sizeof((const int[]){ __VA_ARGS__ }) / sizeof(int))
static int ascending(i32 a, i32 b, void *ctx) { (void)ctx; return a - b; }

/* The Time Attack lobby, a bank per character in SA2's order: the runner
 * standing and running, Cream's Cheese, and the choices in all six languages. */
static const int LOBBY_CHARACTERS[][2] = { {0,9}, {91,100}, {182,191}, {273,282}, {364,373} };

static int menu_specs(Spec *s, int *lobby_bank) {
    int n = 0;
    s[n] = (Spec){ .name = "timeattack", .wedge = 1 };
    LIST(&s[n], 1057, 1058, 1059, 1060, 1061, 1062), n++;
    s[n] = (Spec){ .name = "multiplayer", .wedge = 2 };
    LIST(&s[n], 1073, 1094, 1095, 1096, 1097, 1098), n++;
    /* The language picker previews all six headers. The rest of the text
     * follows the profile language, one VDC bank at a time. */
    for (int lang = 0; lang < 6; lang++) {
        Spec *p = &s[n++];
        *p = (Spec){ .name = fmt("options%d", lang), .options = 1 };
        LIST(p, 950, 952, 953, 954, 955, 957, 958, 962, 963, 1119);
        range(p, 995, 1000, 1), range(p, 1010, 1015, 1);
        if (!lang) range(p, 950, 962, 1);
        else range(p, 974 + lang, 1029 + lang, 5);
        sort(p->anims, p->n, ascending, 0);
        int unique = 0;
        for (int i = 0; i < p->n; i++)
            if (!unique || p->anims[unique-1] != p->anims[i]) p->anims[unique++] = p->anims[i];
        p->n = unique;
    }
    s[n] = (Spec){ .name = "records" };
    LIST(&s[n], 950, 959, 962, 1015, 1016, 1017, 1018, 1019, 1047, 1048, 1049, 1050, 1063, 1064, 1065), n++;
    s[n] = (Spec){ .name = "sound" };
    range(&s[n], 965, 975, 1), range(&s[n], 1030, 1044, 1), LIST(&s[n], 1119), n++;
    *lobby_bank = n;
    for (int c = 0; c < 5; c++) {
        Spec *p = &s[n++];
        *p = (Spec){ .name = fmt("lobby%d", c), .lobby = 1 };
        LIST(p, LOBBY_CHARACTERS[c][0], LOBBY_CHARACTERS[c][1]);
        if (c == 1) LIST(p, 455, 456);
        range(p, 1051, 1057, 1);
    }
    return n;
}

void gen_menus(void) {
    Objects o = objects_load();
    Spec *specs = alloc(24 * sizeof *specs);
    int lobby_bank, n = menu_specs(specs, &lobby_bank);
    Buf all = {0}, table = {0};
    for (int i = 0; i < n; i++) {
        Buf blob = {0};
        int nframes, npieces, desc_bytes, pat_bytes, npats;
        pack_menu(&o, &specs[i], &blob, &nframes, &npieces, &desc_bytes, &pat_bytes, &npats);
        int wedge = blob.n;
        if (specs[i].wedge) wedge_maps(specs[i].wedge == 2, &blob);
        int wedge_bytes = blob.n - wedge;
        align(&blob, 2048);
        check(blob.n <= 0x54000);
        putf(&table, "    { %d, %d, %d, %d, %d, %d }, /* %s: %df %dp */\n", (int)(all.n / 2048), (int)blob.n,
             desc_bytes, pat_bytes, wedge, wedge_bytes, specs[i].name, nframes, npats);
        put(&all, blob.p, blob.n);
        say("menu %s: %d frames, %d pieces, %d VDC1 patterns, %d bytes", specs[i].name, nframes, npieces, npats, (int)blob.n);
    }
    static const char *const storage_rows[] = { "INTERNAL MEMORY", "FX-BMP CARD" }, *const music_rows[] = { "CD-DA", "CHIPTUNE" };
    Buf screens[3] = {{0}};
    boot_screen("SAVE DATA", storage_rows, &screens[0]);
    boot_screen("MUSIC", music_rows, &screens[1]);
    int loading_colors = loading_screen(&screens[2]), sector[3];
    for (int i = 0; i < 3; i++) {
        sector[i] = all.n / 2048;
        put(&all, screens[i].p, screens[i].n);
        align(&all, 2048);
    }
    out("build/menus.bin", &all);
    Buf h = {0};
    putf(&h, "enum { LOBBY_BANK = %d };\n", lobby_bank);
    putf(&h, "enum { MUSIC_SECTOR = %d, MUSIC_BYTES = %d };\n", sector[1], (int)screens[1].n);
    putf(&h, "enum { LOADING_SECTOR = %d, LOADING_BYTES = %d, LOADING_COLORS = %d };\n", sector[2], (int)screens[2].n, loading_colors);
    putf(&h, "enum { BOOT_ROW_BANK = %d, BOOT_COLORS = %d };\n", ROW_BANK, BOOT_BANKS*16);
    putf(&h, "enum { STORAGE_SECTOR = %d, STORAGE_BYTES = %d };\n", sector[0], (int)screens[0].n);
    puts_(&h, "static const struct { unsigned sector, bytes, desc_bytes, pat_bytes, wedge, wedge_bytes; } menu_banks[] = {\n");
    put(&h, table.p, table.n);
    puts_(&h, "};\n");
    int white = solid_color("_ta_and_mp_white_bg"), green = solid_color("_ta_orange_bg"), orange = solid_color("_mp_orange_bg");
    putf(&h, "enum { MENU_WHITE = %d, MENU_GREEN = %d, MENU_ORANGE = %d, MENU_WEDGE_STEPS = %d };\n", white, green, orange, WEDGE_STEPS);
    out("build/menus.h", &h);
}
