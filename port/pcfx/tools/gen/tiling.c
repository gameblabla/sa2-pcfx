/* Cover a sprite frame with as few 16x16 cells and SAT entries as possible.
 *
 * The source art sits on the GBA's 8 pixel tiles, so a 24 pixel ball fills four
 * VDC cells on the plain grid even when 16 pixels hold it. Every cell costs one
 * of the 16 fetches its lines have, and VDC patterns can go anywhere in the
 * frame. */
#include "gen.h"

/* Pattern flag, cells across, cells down, the fewest that must have pixels. */
static const int SHAPES[][4] = { {0x5000, 2, 4, 6}, {0x1000, 2, 2, 3}, {0x2000, 2, 1, 2} };

typedef struct { int x, y; } Point;
typedef struct { Point *p; int n; } Set;
typedef struct { int flag, x, y, n; Point block[8]; } Found;

typedef struct { const u8 *pix; int w, h; } Solid;

static int any(Solid s, int x, int y, int w, int h) {
    for (int j = y; j < y + h && j < s.h; j++)
        for (int i = x; i < x + w && i < s.w; i++)
            if (s.pix[j * s.w + i]) return 1;
    return 0;
}

static Set grid(Solid s, int x0, int y0) {
    Set o = { alloc((size_t)(s.w / 16 + 1) * (s.h / 16 + 1) * sizeof(Point)), 0 };
    for (int y = y0; y < s.h; y += 16)
        for (int x = x0; x < s.w; x += 16)
            if (any(s, x, y, 16, 16)) o.p[o.n++] = (Point){ x, y };
    return o;
}

/* Fewest 16 pixel spans over the set entries of a line. */
static int spans(const u8 *line, int n, int *found) {
    int count = 0;
    for (int at = 0; at < n; at++)
        if (line[at]) found[count++] = at, at += 15;
    return count;
}

/* Rows of spans, then spans in each. turned swaps the two axes. */
static Set rows_first(Solid s, int turned) {
    int w = turned ? s.h : s.w, h = turned ? s.w : s.h;
    Set o = { alloc((size_t)(w / 16 + 1) * (h / 16 + 1) * sizeof(Point)), 0 };
    u8 *line = alloc(w > h ? w : h);
    int *ys = alloc(h * sizeof *ys), *xs = alloc(w * sizeof *xs);
    for (int y = 0; y < h; y++)
        line[y] = turned ? any(s, y, 0, 1, s.h) : any(s, 0, y, s.w, 1);
    int ny = spans(line, h, ys);
    for (int j = 0; j < ny; j++) {
        for (int x = 0; x < w; x++)
            line[x] = turned ? any(s, ys[j], x, 16, 1) : any(s, x, ys[j], 1, 16);
        int nx = spans(line, w, xs);
        for (int i = 0; i < nx; i++)
            o.p[o.n++] = turned ? (Point){ ys[j], xs[i] } : (Point){ xs[i], ys[j] };
    }
    return o;
}

static int by_yx(i32 a, i32 b, void *ctx) {
    const Point *p = ctx;
    return p[a].y != p[b].y ? p[a].y - p[b].y : p[a].x - p[b].x;
}

static int has(Set s, const u8 *live, Point c) {
    for (int i = 0; i < s.n; i++)
        if (s.p[i].x == c.x && s.p[i].y == c.y) return live ? live[i] : 1;
    return 0;
}

/* Join neighbors into the wide shapes. */
static int merge(Set cells, int wide, Found *found) {
    u8 *left = alloc(cells.n + 1);
    i32 *order = alloc((cells.n + 1) * sizeof *order);
    int count = 0;
    memset(left, 1, cells.n);
    for (int i = 0; i < cells.n; i++) order[i] = i;
    sort(order, cells.n, by_yx, cells.p);
    for (int s = 0; wide && s < 3; s++) {
        int flag = SHAPES[s][0], w = SHAPES[s][1], h = SHAPES[s][2], least = SHAPES[s][3];
        /* The candidates are what was left when this shape started. */
        u8 *start = alloc(cells.n + 1);
        memcpy(start, left, cells.n);
        for (int k = 0; k < cells.n; k++) {
            int at = order[k];
            if (!start[at] || !left[at]) continue;
            Found f = { flag, cells.p[at].x, cells.p[at].y, 0, {{0}} };
            int filled = 0, clash = 0;
            for (int j = 0; j < h; j++)
                for (int i = 0; i < w; i++) {
                    Point c = { f.x + 16*i, f.y + 16*j };
                    f.block[f.n++] = c;
                    if (has(cells, left, c)) filled++;
                    /* A cell may be empty, but never one that another piece draws. */
                    else if (has(cells, 0, c)) clash = 1;
                }
            if (filled < least || clash) continue;
            for (int b = 0; b < f.n; b++)
                for (int i = 0; i < cells.n; i++)
                    if (cells.p[i].x == f.block[b].x && cells.p[i].y == f.block[b].y) left[i] = 0;
            found[count++] = f;
        }
    }
    for (int i = 0; i < cells.n; i++)
        if (left[i]) found[count++] = (Found){ 0, cells.p[i].x, cells.p[i].y, 1, {cells.p[i]} };
    return count;
}

static void cell_at(const u8 *image, int w, int h, int x, int y, u8 *o) {
    memset(o, 0, 128);
    for (int row = 0; row < 16 && y + row < h; row++)
        for (int col = 0; col < 16 && x + col < w; col++) {
            int v = image[(y + row) * w + x + col];
            for (int plane = 0; plane < 4; plane++)
                if (v & 1 << plane) o[plane*32 + row*2 + (col < 8)] |= 0x80 >> (col & 7);
        }
}

static int found_order(i32 a, i32 b, void *ctx) {
    const Found *f = ctx;
    return f[a].y != f[b].y ? f[a].y - f[b].y : f[a].x - f[b].x;
}

typedef struct { int n; Piece *p; } Tiled;

static Tiled tile_slow(const u8 *cells, int w, int h, int wide) {
    u8 *image = cell_pixels(cells, w, h);
    Solid s = { image, (w + 15) / 16 * 16, (h + 15) / 16 * 16 };
    if (!any(s, 0, 0, s.w, s.h)) return (Tiled){0, 0};
    int top = 0, left = 0;
    while (!any(s, 0, top, s.w, 1)) top++;
    while (!any(s, left, 0, 1, s.h)) left++;
    Set layouts[6] = { grid(s, 0, 0), grid(s, left, top), grid(s, left, 0), grid(s, 0, top),
                       rows_first(s, 0), rows_first(s, 1) };
    Found *best = 0, *found = 0;
    int bestn = 0, bestcost = 0;
    for (int l = 0; l < 6; l++) {
        found = alloc((layouts[l].n + 1) * sizeof *found);
        int n = merge(layouts[l], wide, found), cost = n;
        for (int i = 0; i < n; i++) cost += 2 * found[i].n;
        /* Fetches matter most. Keep the shared source grid unless one is saved. */
        if (!best || cost < bestcost) best = found, bestn = n, bestcost = cost;
    }
    i32 *order = alloc(bestn * sizeof *order);
    for (int i = 0; i < bestn; i++) order[i] = i;
    sort(order, bestn, found_order, best);
    Piece *r = alloc(bestn * sizeof *r);
    for (int i = 0; i < bestn; i++) {
        const Found *f = &best[order[i]];
        u8 *data = alloc(128 * f->n);
        for (int c = 0; c < f->n; c++) cell_at(image, s.w, s.h, f->block[c].x, f->block[c].y, data + 128*c);
        r[i] = (Piece){ f->flag, f->x, f->y, f->n, data };
    }
    return (Tiled){ bestn, r };
}

/* Frames repeat from bank to bank. */
int tile_frame(const u8 *cells, int w, int h, int wide, const Piece **pieces) {
    static Map seen;
    static Tiled *done;
    static int cap;
    size_t bytes = (size_t)((w + 15) / 16) * ((h + 15) / 16) * 128;
    u8 *key = alloc(bytes + 6);
    memcpy(key, cells, bytes);
    set16(key + bytes, w), set16(key + bytes + 2, h), set16(key + bytes + 4, wide);
    int i = map_find(&seen, key, bytes + 6);
    if (i < 0) {
        i = map_add(&seen, key, bytes + 6, 0);
        if (i >= cap) {
            Tiled *t = alloc((cap = cap * 2 + 1024) * sizeof *t);
            if (i) memcpy(t, done, i * sizeof *t);
            done = t;
        }
        done[i] = tile_slow(cells, w, h, wide);
    }
    *pieces = done[i].p;
    return done[i].n;
}
