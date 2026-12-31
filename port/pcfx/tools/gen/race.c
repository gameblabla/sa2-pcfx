/* The menus of the two-player modes and the art of their split view. */
#include "gen.h"
#include "race_palette.h"

/* An RGB canvas, 0xRRGGBB per pixel. */
typedef struct { int w, h; u32 *p; } Canvas;
/* A sprite with transparent pixels, marked CLEAR. */
#define CLEAR 0xffffffffu

#define WHITE 0xfffaff
#define INK 0x101433
#define GOLD 0xffdb35
#define KEY 0x00ff00
static const u32 ACCENTS[] = { 0x42edff, 0xff8770 };
static const char *const NAMES[] = { "SONIC", "CREAM", "TAILS", "KNUCKLES", "AMY" };

/* Small block capitals drawn directly on the native pixel grid. */
static const char FONT_CHARS[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-<>";
static const char *const FONT[] = {
    "0e11111f111111","1e11111e11111e","0f10101010100f","1e11111111111e",
    "1f10101e10101f","1f10101e101010","0f10101711110f","1111111f111111",
    "1f04040404041f","0702020212120c","11121418141211","1010101010101f",
    "111b1515111111","11191513111111","0e11111111110e","1e11111e101010",
    "0e11111115120d","1e11111e141211","0f10100e01011e","1f040404040404",
    "1111111111110e","11111111110a04","1111111515150a","11110a040a1111",
    "11110a04040404","1f01020408101f","0e11131519110e","040c040404040e",
    "0e11010204081f","1e01010e01011e","02060a121f0202","1f10101e01011e",
    "0e10101e11110e","1f010204080808","0e11110e11110e","0e11110f01010e",
    "0000001f000000","01020408040201","10080402040810" };

static Canvas canvas(int w, int h, u32 fill) {
    Canvas c = { w, h, alloc((size_t)w * h * 4) };
    for (int i = 0; i < w*h; i++) c.p[i] = fill;
    return c;
}
static void dot(Canvas *c, int x, int y, u32 color) {
    if (x >= 0 && x < c->w && y >= 0 && y < c->h) c->p[y*c->w + x] = color;
}
/* Both corners are inclusive. */
static void rectangle(Canvas *c, int x0, int y0, int x1, int y1, u32 color) {
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) dot(c, x, y, color);
}
/* Scanline fill as PIL does it: the left edge rounds half up, the right half down. */
static void polygon(Canvas *c, u32 color, int n, const int *v) {
    int top = v[1], bottom = v[1];
    for (int i = 0; i < n; i++) top = imin(top, v[2*i+1]), bottom = imax(bottom, v[2*i+1]);
    for (int y = top; y <= bottom; y++) {
        double x[16];
        int k = 0;
        for (int i = 0; i < n; i++) {
            int x0 = v[2*i], y0 = v[2*i+1], x1 = v[2*((i+1)%n)], y1 = v[2*((i+1)%n)+1];
            if (y0 == y1) {
                if (y0 == y)
                    for (int a = imin(x0, x1); a <= imax(x0, x1); a++) dot(c, a, y, color);
                continue;
            }
            int lo = imin(y0, y1), hi = imax(y0, y1);
            if (y < lo || y > hi || (y == hi && y != bottom)) continue;
            x[k++] = x0 + (y - y0) * (double)(x1 - x0) / (y1 - y0);
        }
        for (int i = 1; i < k; i++)
            for (int j = i; j > 0 && x[j] < x[j-1]; j--) { double t = x[j]; x[j] = x[j-1], x[j-1] = t; }
        for (int i = 0; i + 1 < k; i += 2)
            for (int a = (int)m_floor(x[i] + 0.5); a <= (int)-m_floor(0.5 - x[i+1]); a++) dot(c, a, y, color);
    }
}
#define POLY(c, color, ...) do { const int v_[] = { __VA_ARGS__ }; polygon(c, color, sizeof v_ / sizeof *v_ / 2, v_); } while (0)

/* A box of radius 3 with a 2 pixel outline. */
static void rounded(Canvas *c, int x0, int y0, int x1, int y1, u32 fill, u32 outline) {
    static const int inset[] = { 2, 1 };
    for (int y = y0; y <= y1; y++) {
        int edge = imin(y - y0, y1 - y), in = edge < 2 ? inset[edge] : 0;
        for (int x = x0 + in; x <= x1 - in; x++)
            dot(c, x, y, x >= x0 + 2 && x <= x1 - 2 && y >= y0 + 2 && y <= y1 - 2 ? fill : outline);
    }
}

static void paste(Canvas *d, const Canvas *s, int x, int y) {
    for (int j = 0; j < s->h; j++)
        for (int i = 0; i < s->w; i++)
            if (s->p[j*s->w + i] != CLEAR) dot(d, x + i, y + j, s->p[j*s->w + i]);
}
static Canvas crop(const Canvas *s, int x0, int y0, int w, int h) {
    Canvas d = canvas(w, h, CLEAR);
    for (int y = 0; y < h && y0 + y < s->h; y++)
        for (int x = 0; x < w && x0 + x < s->w; x++) d.p[y*w + x] = s->p[(y0+y)*s->w + x0 + x];
    return d;
}
static Canvas bbox(const Canvas *s) {
    int x0 = s->w, y0 = s->h, x1 = 0, y1 = 0;
    for (int y = 0; y < s->h; y++)
        for (int x = 0; x < s->w; x++)
            if (s->p[y*s->w + x] != CLEAR)
                x0 = imin(x0, x), y0 = imin(y0, y), x1 = imax(x1, x + 1), y1 = imax(y1, y + 1);
    check(x1 > x0);
    return crop(s, x0, y0, x1 - x0, y1 - y0);
}

static Objects objects;

static int clamp255(double v) { return imax(0, imin(255, (int)m_round(v))); }

static Canvas sprite(int anim, int index) {
    const Record *r = 0;
    for (int i = 0, k = 0; i < objects.n && !r; i++)
        if (objects.r[i].anim == anim && k++ == index) r = &objects.r[i];
    check(r);
    u8 *cells = cell_pixels(objects.archive + r->off + 32, r->w, r->h);
    int pw = (r->w + 15) / 16 * 16;
    u32 pal[16];
    for (int i = 0; i < 16; i++) {
        int c = get16(objects.archive + r->off + 2*i), y = c >> 8, u = (c & 240) - 128, v = (c & 15)*16 - 128;
        pal[i] = (u32)clamp255(y + 1.402*v) << 16 | clamp255(y - .344*u - .714*v) << 8 | clamp255(y + 1.772*u);
    }
    Canvas o = canvas(r->w, r->h, CLEAR);
    for (int y = 0; y < r->h; y++)
        for (int x = 0; x < r->w; x++)
            if (cells[y*pw + x]) o.p[y*r->w + x] = pal[cells[y*pw + x]];
    return o;
}

static Canvas ICONS[5], ART[5];

static void label(Canvas *c, int x, int y, const char *text, u32 fill, int scale, int slant) {
    for (; *text; text++) {
        if (*text != ' ') {
            const char *at = FONT_CHARS;
            while (*at != *text) check(*at), at++;
            const char *g = FONT[at - FONT_CHARS];
            for (int j = 0; j < 7; j++) {
                int hi = g[2*j] <= '9' ? g[2*j] - '0' : g[2*j] - 'a' + 10;
                int lo = g[2*j+1] <= '9' ? g[2*j+1] - '0' : g[2*j+1] - 'a' + 10;
                int bits = hi << 4 | lo;
                for (int i = 0; i < 5; i++)
                    if (bits & (16 >> i)) {
                        int xx = x + i*scale + (slant ? (6 - j)/2 : 0), yy = y + j*scale;
                        rectangle(c, xx, yy, xx + scale - 1 + slant, yy + scale - 1, fill);
                    }
            }
        }
        x += 6*scale + slant;
    }
}

static Canvas panel(int id, int ch, int ready) {
    u32 accent = ACCENTS[id], bg = id ? 0x8c2847 : 0x17437b, dark = id ? 0x501f48 : 0x122759;
    Canvas im = canvas(256, 80, INK);
    POLY(&im, dark, 8,1, 255,1, 247,78, 0,78);
    POLY(&im, bg, 8,1, 178,1, 148,78, 0,78);
    POLY(&im, accent, 8,1, 98,1, 91,15, 6,15);
    rectangle(&im, 7, 1, 254, 2, accent); /* lines of width 2 and 1 */
    rectangle(&im, 1, 78, 246, 78, accent);
    label(&im, 16, 5, id ? "PLAYER 2" : "PLAYER 1", INK, 1, 1);
    label(&im, 15, 24, NAMES[ch], INK, 2, 1);
    label(&im, 15, 22, NAMES[ch], WHITE, 2, 1);
    if (ready) {
        rectangle(&im, 104, 3, 142, 15, GOLD);
        label(&im, 108, 6, "READY", INK, 1, 1);
    } else {
        label(&im, 10, 54, "<", accent, 1, 0);
        label(&im, 162, 54, ">", accent, 1, 0);
    }
    for (int i = 0; i < 5; i++) {
        if (ready && i != ch) continue;
        int x = 20 + i*28;
        rounded(&im, x, 46, x + 23, 69, i == ch ? GOLD : INK, i == ch ? WHITE : dark);
        paste(&im, &ICONS[i], x + 4, 50);
        if (i == ch) POLY(&im, GOLD, x+7,41, x+15,41, x+11,45);
    }
    Canvas art = bbox(&ART[ch]);
    /* Keep the original pixels. The panel's lower edge crops the legs. */
    art.h = imin(art.h, 75);
    paste(&im, &art, 207 - art.w/2, 78 - art.h);
    return im;
}

static const char *const ZONES[] = { "LEAF FOREST", "HOT CRATER", "MUSIC PLANT", "ICE PARADISE",
                                     "SKY CANYON", "TECHNO BASE", "EGG UTOPIA" };
static const struct { const char *name, *lines[3]; int icons; } MODES[] = {
    { "ZONE RACE", { "FIRST TO THE GOAL WINS", "10 MINUTES - SPECIAL ITEMS", "ANY CLEARED ZONE" }, 5 },
    { "RING HUNT", { "MOST RINGS IN 3 MINUTES WINS", "HIT YOUR RIVAL TO TAKE RINGS", "SONIC AGAINST CREAM" }, 2 },
};

static Canvas mode_panel(int mode, int chosen) {
    Canvas im = canvas(256, 80, INK);
    u32 accent = chosen ? GOLD : 0x5a648c;
    POLY(&im, chosen ? 0x17437b : 0x1a2046, 8,1, 255,1, 247,78, 0,78);
    POLY(&im, accent, 8,1, 255,1, 253,19, 6,19);
    label(&im, 16, 4, MODES[mode].name, INK, 2, 1);
    for (int i = 0; i < 3; i++) label(&im, 16, 28 + 11*i, MODES[mode].lines[i], chosen ? WHITE : 0x8c96b4, 1, 0);
    for (int i = 0; i < MODES[mode].icons; i++) paste(&im, &ICONS[i], 16 + 20*i, 60);
    if (mode)
        for (int i = 0; i < 3; i++) {
            Canvas ring = sprite(726, 0);
            paste(&im, &ring, 62 + 18*i, 60);
        }
    if (chosen) POLY(&im, GOLD, 232,34, 242,42, 232,50);
    rectangle(&im, 1, 78, 246, 78, accent);
    return im;
}

/* Act 0 and 1 are the cursor. 2 is a row without it. */
static Canvas zone_row(int zone, int act) {
    Canvas im = canvas(256, 24, INK);
    int chosen = act < 2;
    POLY(&im, chosen ? 0x17437b : 0x1a2046, 6,1, 255,1, 249,22, 0,22);
    Canvas full = sprite(1116, zone), icon = bbox(&full);
    if (icon.h > 20) {
        Canvas small = canvas(icon.w * 20 / icon.h, 20, CLEAR);
        double xs = (double)icon.w / small.w, ys = (double)icon.h / 20, yo = ys * 0.5;
        for (int y = 0; y < 20; y++, yo += ys) {
            double xo = xs * 0.5;
            for (int x = 0; x < small.w; x++, xo += xs) small.p[y*small.w + x] = icon.p[(int)yo*icon.w + (int)xo];
        }
        icon = small;
    }
    paste(&im, &icon, 24 - icon.w/2, 12 - icon.h/2);
    u32 text = chosen ? WHITE : 0x8c96b4;
    label(&im, 44, 8, fmt("%d %s", zone + 1, ZONES[zone]), text, 1, 0);
    for (int i = 0; i < 2; i++) {
        int x = 164 + 42*i;
        if (i == act) rectangle(&im, x, 4, x + 37, 19, GOLD);
        label(&im, x + 4, 8, fmt("ACT %d", i + 1), i == act ? INK : text, 1, 0);
    }
    return im;
}

typedef struct { int x; const char *text; u32 fill; int scale; } Text;
/* A header or a footer. */
static Canvas strip(int height, const Text *t, int n) {
    Canvas im = canvas(256, height, INK);
    for (int x = 0; x < 256; x += 8)
        for (int y = 0; y < height; y += 8)
            if ((x + y) % 16) rectangle(&im, x, y, x + 7, y + 7, 0x191e42);
    for (int i = 0; i < n; i++)
        label(&im, t[i].x, 8 + (height == 40 ? 15 : 9) - 4*t[i].scale, t[i].text, t[i].fill, t[i].scale, 1);
    return im;
}

#define COUNTDOWN 20 /* Seconds to pick a runner */
/* The seconds that are left, for the last four columns of the header. */
static Canvas countdown(int n) {
    Canvas im = strip(40, (const Text[]){ {13, "PICK A RUNNER", GOLD, 2} }, 1);
    label(&im, n > 9 ? 222 : 234, 9, fmt("%d", n), n > 5 ? WHITE : ACCENTS[1], 2, 1);
    return im;
}

/* The art of the split view shares one sprite palette. */
static Canvas banner(const char *text) {
    Canvas im = canvas(96, 16, KEY);
    POLY(&im, INK, 6,0, 95,0, 89,15, 0,15);
    rectangle(&im, 6, 0, 95, 0, GOLD);
    rectangle(&im, 0, 15, 89, 15, GOLD);
    label(&im, (96 - 6*(int)strlen(text)) / 2, 4, text, WHITE, 1, 0);
    return im;
}

/* SA2's own arrow in the player's color, pointing up, up right or right. */
static Canvas cursor(int id, int angle) {
    Canvas source = sprite(863, 0), turned = source;
    check(source.w == 16 && source.h == 16);
    if (angle) {
        turned = canvas(16, 16, CLEAR);
        if (angle == 90)
            for (int y = 0; y < 16; y++)
                for (int x = 0; x < 16; x++) turned.p[y*16 + x] = source.p[(15-x)*16 + y];
        else {
            /* PIL rotate(-45): 16.16 fixed point from the pixel centers. */
            double a = 45 * (3.14159265358979323846 / 180.0), c = m_cos(a), s = m_sin(a);
            c = m_round(c * 1e15) / 1e15, s = m_round(s * 1e15) / 1e15;
            double m[6] = { c, s, 0, -s, c, 0 };
            m[2] = m[0]*-8.0 + m[1]*-8.0 + 8.0, m[5] = m[3]*-8.0 + m[4]*-8.0 + 8.0;
            int fix[6];
            for (int i = 0; i < 6; i++) {
                double v = m[i];
                if (i == 2) v += m[0]*0.5 + m[1]*0.5;
                if (i == 5) v += m[3]*0.5 + m[4]*0.5;
                fix[i] = (int)m_floor(v * 65536.0 + 0.5);
            }
            for (int y = 0; y < 16; y++)
                for (int x = 0; x < 16; x++) {
                    int sx = (fix[2] + fix[1]*y + fix[0]*x) >> 16, sy = (fix[5] + fix[4]*y + fix[3]*x) >> 16;
                    if (sx >= 0 && sx < 16 && sy >= 0 && sy < 16) turned.p[y*16 + x] = source.p[sy*16 + sx];
                }
        }
    }
    Canvas im = canvas(16, 16, KEY);
    u32 accent = ACCENTS[id];
    u32 dark = (accent >> 16) * 5 / 8 << 16 | (accent >> 8 & 255) * 5 / 8 << 8 | (accent & 255) * 5 / 8;
    for (int i = 0; i < 256; i++) {
        u32 v = turned.p[i];
        if (v == CLEAR) continue;
        int r = v >> 16, g = v >> 8 & 255, b = v & 255;
        im.p[i] = imin(r, imin(g, b)) > 160 ? 0xfffaff : imax(r, imax(g, b)) < 70 ? 0x101433 : g > 60 ? accent : dark;
    }
    return im;
}

/* Sits above a runner that is in view. */
static Canvas marker(int id) {
    Canvas im = canvas(16, 16, KEY);
    POLY(&im, INK, 0,0, 15,0, 15,9, 10,9, 8,14, 7,14, 5,9, 0,9);
    POLY(&im, ACCENTS[id], 1,1, 14,1, 14,8, 9,8, 8,12, 7,12, 6,8, 1,8);
    label(&im, 2, 1, "P", INK, 1, 0);
    label(&im, 9, 1, id ? "2" : "1", INK, 1, 0);
    return im;
}

static const char *const PLATES[] = { "WINNER", "DEFEAT", "DRAW", "RUN REMATCH", "SEL MENU", "PAUSED" };
#define NPLATES 6

typedef struct { u32 color; int count; } Count;
static int most_first(i32 a, i32 b, void *ctx) {
    const Count *c = ctx;
    if (c[a].count != c[b].count) return c[b].count - c[a].count;
    return c[a].color < c[b].color ? 1 : c[a].color > c[b].color ? -1 : 0;
}

static int rgb_color(u32 c) { return color(c >> 16, c >> 8 & 255, c & 255); }

static void view_art(Buf *o) {
    Canvas images[32];
    int n = 0;
    for (int i = 0; i < NPLATES; i++) images[n++] = banner(PLATES[i]);
    for (int id = 0; id < 2; id++) {
        for (int angle = 0; angle <= 90; angle += 45) images[n++] = cursor(id, angle);
        images[n++] = marker(id);
    }
    for (int anim = 879; anim <= 880; anim++) {
        Canvas flag = sprite(anim, 0), im = canvas(16, 16, KEY);
        paste(&im, &flag, 0, 0);
        images[n++] = im;
    }
    Canvas sheet = canvas(96, 16*n, KEY);
    for (int i = 0; i < n; i++) paste(&sheet, &images[i], 0, 16*i);
    Map seen = {0};
    Count *counts = alloc(4096 * sizeof *counts);
    for (int i = 0; i < sheet.w * sheet.h; i++) {
        int k = map_add(&seen, &sheet.p[i], 4, 0);
        check(k < 4096);
        counts[k].color = sheet.p[i], counts[k].count++;
    }
    /* Keep the most used colors and draw the few others with the nearest one. */
    i32 *order = alloc(seen.n * sizeof *order);
    for (int i = 0; i < seen.n; i++) order[i] = i;
    sort(order, seen.n, most_first, counts);
    u32 colors[15] = {0};
    int ncolors = 0;
    for (int i = 0; i < seen.n && ncolors < 15; i++)
        if (counts[order[i]].color != KEY) colors[ncolors++] = counts[order[i]].color;
    Buf art = {0};
    for (int k = 0; k < n; k++) {
        const Canvas *im = &images[k];
        u8 *index = alloc(im->w * im->h);
        for (int i = 0; i < im->w * im->h; i++) {
            u32 c = im->p[i];
            if (c == KEY) continue;
            int best = 0, dist = 1 << 30;
            for (int j = 0; j < ncolors; j++) {
                int dr = (int)(colors[j] >> 16) - (int)(c >> 16), dg = (int)(colors[j] >> 8 & 255) - (int)(c >> 8 & 255),
                    db = (int)(colors[j] & 255) - (int)(c & 255), d = dr*dr + dg*dg + db*db;
                if (d < dist) dist = d, best = j;
            }
            index[i] = 1 + best;
        }
        Cell *cells;
        int nc = encode_vdc_pieces(index, im->w, im->h, 1, &cells);
        for (int i = 0; i < nc; i++) put(&art, cells[i].data, 128);
    }
    put16(o, 0x88);
    for (int i = 0; i < 15; i++) put16(o, rgb_color(colors[i]));
    put(o, art.p, art.n);
}

/* One atlas of 256-pixel strips. The game places their map rows. */
static void menus(Buf *o, Buf *defines) {
    static Canvas strips[64];
    int starts[16], nstrips = 0, n = 0;
    static const char *const names[] = { "MODE_HEAD", "ZONE_HEAD", "MODE_FOOT", "RACER_FOOT", "ZONE_FOOT",
                                         "BLANK", "MODES", "RACERS", "ZONES", "COUNTDOWN" };
#define GROUP() (starts[nstrips++] = n)
#define STRIP(height, ...) do { const Text t_[] = { __VA_ARGS__ }; GROUP(); \
        strips[n++] = strip(height, t_, sizeof t_ / sizeof *t_); } while (0)
    STRIP(40, {13, "MULTIPLAYER", GOLD, 2}, {166, "2 PLAYERS", WHITE, 1});
    STRIP(40, {13, "ZONE RACE", GOLD, 2}, {151, "PICK A ZONE", WHITE, 1});
    STRIP(32, {16, "P1 PICKS", ACCENTS[0], 1}, {94, "RUN OK", GOLD, 1}, {188, "II BACK", ACCENTS[1], 1});
    STRIP(32, {16, "<> PICK", ACCENTS[0], 1}, {86, "RUN READY", GOLD, 1}, {188, "II BACK", ACCENTS[1], 1});
    STRIP(32, {16, "P1 PICKS", ACCENTS[0], 1}, {86, "RUN START", GOLD, 1}, {188, "II BACK", ACCENTS[1], 1});
    GROUP(); strips[n++] = canvas(256, 24, INK);
    GROUP();
    for (int m = 0; m < 2; m++)
        for (int c = 0; c < 2; c++) strips[n++] = mode_panel(m, c);
    GROUP();
    for (int ready = 0; ready < 2; ready++)
        for (int id = 0; id < 2; id++)
            for (int ch = 0; ch < 5; ch++) strips[n++] = panel(id, ch, ready);
    GROUP();
    for (int z = 0; z < 7; z++)
        for (int a = 0; a < 3; a++) strips[n++] = zone_row(z, a);
    GROUP();
    for (int i = 0; i <= COUNTDOWN; i++) strips[n++] = countdown(i);
    int height = 0;
    for (int i = 0; i < n; i++) height += strips[i].h;
    Canvas all = canvas(256, height, INK);
    for (int i = 0, g = 0, y = 0; i < n; i++) {
        if (g < nstrips && starts[g] == i) putf(defines, "#define RACE_%s %d\n", names[g], y/8), g++;
        paste(&all, &strips[i], 0, y);
        y += strips[i].h;
    }
    /* The listed colors first; art that brings new ones adds them behind. */
    Map palette = {0};
    u32 listed[256];
    for (unsigned i = 0; i < sizeof RACE_PALETTE / 3; i++) {
        u32 c = RACE_PALETTE[i][0] << 16 | RACE_PALETTE[i][1] << 8 | RACE_PALETTE[i][2];
        listed[map_add(&palette, &c, 4, 0)] = c;
    }
    u8 *index = alloc((size_t)256 * height);
    for (int i = 0; i < 256*height; i++) {
        int k = map_add(&palette, &all.p[i], 4, 0);
        check(k < 255);
        listed[k] = all.p[i], index[i] = k;
    }
    Map dictionary = {0};
    Buf bat = {0};
    for (int y = 0; y < height; y += 8)
        for (int x = 0; x < 256; x += 8) {
            u8 tile[64];
            for (int k = 0; k < 64; k++) tile[k] = index[(y + k/8)*256 + x + k%8] + 1;
            put16(&bat, map_add(&dictionary, tile, 64, 0));
        }
    check(dictionary.n * 64 <= 0x24000);
    put16(o, 0x88);
    for (int i = 0; i < 255; i++) put16(o, rgb_color(i < palette.n ? listed[i] : 0));
    put(o, bat.p, bat.n);
    for (int i = 0; i < dictionary.n; i++)
        for (int k = 0; k < 64; k++) put8(o, dictionary.e[i].key[k ^ 1]);
    putf(defines, "#define RACE_ROWS %d\n#define RACE_SECONDS %d\n", height/8, COUNTDOWN);
    say("race menus: %d tiles, %d rows", dictionary.n, height/8);
}

void gen_race(void) {
    objects = objects_load();
    /* The life icons use a different order than the character IDs. */
    static const int icons[] = { 0, 3, 1, 2, 4 }, art[] = { 0, 4, 12, 16, 24 };
    for (int i = 0; i < 5; i++) ICONS[i] = sprite(1125, icons[i]), ART[i] = sprite(736, art[i]);
    Buf data = {0}, defines = {0}, view = {0};
    menus(&data, &defines);
    int ui = data.n;
    view_art(&view);
    put(&data, view.p, view.n);
    align(&data, 2048);
    putf(&defines, "#define RACE_UI_SIZE %d\n#define RACE_ART %d\n#define RACE_ART_PATTERNS %d\nenum { ",
         (int)data.n, ui, (int)((view.n - 32) / 128));
    static const char *const names[] = { "WINNER", "DEFEAT", "DRAW", "REMATCH", "MENU", "PAUSED" };
    for (int i = 0; i < 6; i++) putf(&defines, i ? ", PLATE_%s = %d" : "PLATE_%s = %d", names[i], 6*i);
    putf(&defines, ", CURSOR_ART = %d, FLAG_ART = %d };\n", 6*NPLATES, 6*NPLATES + 8);
    out("build/race.bin", &data);
    out("build/race.h", &defines);
}
