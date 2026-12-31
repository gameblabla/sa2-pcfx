#include <stdarg.h>
#include "gen.h"

void put(Buf *b, const void *p, size_t n) {
    if (b->n + n + 1 > b->cap) {
        size_t cap = b->cap * 2 + n + 64;
        u8 *q = alloc(cap);
        if (b->n) memcpy(q, b->p, b->n);
        b->p = q, b->cap = cap;
    }
    if (n) memcpy(b->p + b->n, p, n);
    b->n += n;
}
void put8(Buf *b, u32 v) { u8 c = v; put(b, &c, 1); }
void put16(Buf *b, u32 v) { u8 c[2]; set16(c, v); put(b, c, 2); }
void put32(Buf *b, u32 v) { u8 c[4]; set32(c, v); put(b, c, 4); }
void zeros(Buf *b, size_t n) { static const u8 z[256]; while (n) { size_t k = n < 256 ? n : 256; put(b, z, k); n -= k; } }
void align(Buf *b, size_t to) { zeros(b, (to - b->n % to) % to); }
void puts_(Buf *b, const char *s) { put(b, s, strlen(s)); }
void putd(Buf *b, i64 v) {
    char t[24]; int i = 24;
    u64 u = v < 0 ? -(u64)v : (u64)v;
    do t[--i] = '0' + u % 10; while (u /= 10);
    if (v < 0) t[--i] = '-';
    put(b, t + i, 24 - i);
}
static void vputf(Buf *b, const char *f, va_list ap) {
    for (; *f; f++) {
        if (*f != '%') { put8(b, *f); continue; }
        switch (*++f) {
        case 'd': putd(b, va_arg(ap, int)); break;
        case 'u': putd(b, va_arg(ap, unsigned)); break;
        case 's': puts_(b, va_arg(ap, const char *)); break;
        default: put8(b, *f);
        }
    }
}
void putf(Buf *b, const char *f, ...) { va_list ap; va_start(ap, f); vputf(b, f, ap); va_end(ap); }
char *fmt(const char *f, ...) {
    Buf b = {0}; va_list ap; va_start(ap, f); vputf(&b, f, ap); va_end(ap);
    put8(&b, 0);
    return (char *)b.p;
}
void host_say(const char *);
void say(const char *f, ...) {
    Buf b = {0}; va_list ap; va_start(ap, f); vputf(&b, f, ap); va_end(ap);
    put8(&b, 0);
    host_say((char *)b.p);
}
void out(const char *path, const Buf *b) { fs_write(path, b->p, b->n); }

void push(Ints *a, i32 v) {
    if (a->n == a->cap) {
        int cap = a->cap * 2 + 16;
        i32 *q = alloc(cap * sizeof *q);
        if (a->n) memcpy(q, a->v, a->n * sizeof *q);
        a->v = q, a->cap = cap;
    }
    a->v[a->n++] = v;
}

static void msort(i32 *v, i32 *t, int n, int (*cmp)(i32, i32, void *), void *ctx) {
    if (n < 2) return;
    int m = n / 2;
    msort(v, t, m, cmp, ctx);
    msort(v + m, t, n - m, cmp, ctx);
    if (cmp(v[m - 1], v[m], ctx) <= 0) return;
    memcpy(t, v, m * sizeof *v);
    int i = 0, j = m, k = 0;
    while (i < m && j < n) v[k++] = cmp(v[j], t[i], ctx) < 0 ? v[j++] : t[i++];
    while (i < m) v[k++] = t[i++];
}
void sort(i32 *v, int n, int (*cmp)(i32, i32, void *), void *ctx) {
    msort(v, alloc((n / 2 + 1) * sizeof *v), n, cmp, ctx);
}

static u32 hash(const u8 *p, size_t n) {
    u64 h = 0x9E3779B97F4A7C15ull ^ n;
    for (; n >= 8; p += 8, n -= 8) { u64 v; memcpy(&v, p, 8); h = (h ^ v) * 0x2545F4914F6CDD1Dull; h ^= h >> 29; }
    while (n--) h = (h ^ *p++) * 0x100000001b3ull;
    return (u32)(h ^ h >> 32);
}
static int probe(const Map *m, const void *key, size_t len) {
    u32 i = hash(key, len) & (m->slots - 1);
    for (;; i = (i + 1) & (m->slots - 1)) {
        int e = m->slot[i] - 1;
        if (e < 0 || (m->e[e].len == len && !memcmp(m->e[e].key, key, len))) return i;
    }
}
int map_find(const Map *m, const void *key, size_t len) {
    return m->slots ? m->slot[probe(m, key, len)] - 1 : -1;
}
int map_add(Map *m, const void *key, size_t len, i32 value) {
    if (m->n * 2 >= m->slots) {
        m->slots = m->slots ? m->slots * 2 : 64;
        m->slot = alloc(m->slots * sizeof *m->slot);
        for (int i = 0; i < m->n; i++) m->slot[probe(m, m->e[i].key, m->e[i].len)] = i + 1;
    }
    int at = probe(m, key, len);
    if (m->slot[at]) return m->slot[at] - 1;
    if (m->n == m->cap) {
        m->cap = m->cap * 2 + 32;
        Entry *e = alloc(m->cap * sizeof *e);
        if (m->n) memcpy(e, m->e, m->n * sizeof *e);
        m->e = e;
    }
    u8 *copy = alloc(len + 1);
    memcpy(copy, key, len);
    m->e[m->n] = (Entry){ copy, len, value };
    m->slot[at] = m->n + 1;
    return m->n++;
}

const char *find(const char *s, const char *needle) {
    size_t n = strlen(needle);
    for (; *s; s++)
        if (*s == *needle && !__builtin_strncmp(s, needle, n)) return s;
    return 0;
}
const char *skip_past(const char *s, const char *needle) {
    const char *at = find(s, needle);
    if (!at) die(fmt("missing \"%s\"", needle));
    return at + strlen(needle);
}
static int digit(int c) {
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : 99;
}
int parse_int(const char **s) {
    const char *p = *s;
    while (*p && digit(*p) > 9) p++;
    check(*p);
    int base = 10, v = 0;
    if (p[0] == '0' && p[1] == 'x') base = 16, p += 2;
    while (digit(*p) < base) v = v * base + digit(*p++);
    *s = p;
    return v;
}
static int word(int c) { return digit(c) <= 9 || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
/* Numbers in C source, outside comments and identifiers. */
int next_number(const char **s, const char *end, i64 *value) {
    for (const char *p = *s; p < end; p++) {
        if (p[0] == '/' && p[1] == '*') { p = skip_past(p + 2, "*/") - 1; continue; }
        if (p[0] == '/' && p[1] == '/') { while (p < end && *p != '\n') p++; continue; }
        if (digit(*p) <= 9 && (p == *s || (!word(p[-1]) && p[-1] != '.'))) {
            int base = 10; u64 v = 0;
            if (p[0] == '0' && p[1] == 'x' && digit(p[2]) < 16) base = 16, p += 2;
            while (digit(*p) < base) v = v * base + digit(*p++);
            *value = v, *s = p;
            return 1;
        }
    }
    return 0;
}

/* Python's sum() of floats is compensated; the palette depends on it. */
static double sum3(double a, double b, double c) {
    double sum = 0, comp = 0, v[3] = { a, b, c };
    for (int i = 0; i < 3; i++) {
        double t = sum + v[i];
        comp += __builtin_fabs(sum) >= __builtin_fabs(v[i]) ? (sum - t) + v[i] : (v[i] - t) + sum;
        sum = t;
    }
    return sum + comp;
}

static int color_slow(int r, int g, int b) {
    int y = (77*r + 150*g + 29*b) >> 8;
    int u = 128 + ((b - y) * 144 >> 8), v = 128 + ((r - y) * 182 >> 8), word = 0;
    double best = __builtin_inf();
    /* Pick the closest legal RGB result after chroma quantization. */
    for (int a = imax(0, u/16 - 2); a < imin(16, u/16 + 4); a++)
        for (int c = imax(0, v/16 - 2); c < imin(16, v/16 + 4); c++) {
            int du = (a - 8) * 16, dv = (c - 8) * 16;
            double o[3] = { 1.402 * dv, -0.344 * du - 0.714 * dv, 1.772 * du };
            double mn = dmin(o[0], dmin(o[1], o[2]));
            double mx = dmax(o[0], dmax(o[1], o[2]));
            int lo = imax(0, 2 - (int)mn), hi = imin(255, 253 - (int)mx);
            if (lo > hi) continue;
            int luma = imin(hi, imax(lo, (int)m_round((r + g + b - sum3(o[0], o[1], o[2])) / 3)));
            double e0 = luma + o[0] - r, e1 = luma + o[1] - g, e2 = luma + o[2] - b;
            double error = sum3(e0 * e0, e1 * e1, e2 * e2);
            if (error < best) best = error, word = luma << 8 | a << 4 | c;
        }
    return word;
}
int color(int r, int g, int b) {
    static Map seen;
    u32 key = r << 16 | g << 8 | b;
    int i = map_find(&seen, &key, 4);
    if (i < 0) i = map_add(&seen, &key, 4, color_slow(r, g, b));
    return seen.e[i].value;
}
int color_555(u32 v) {
    return color((v & 31) * 255 / 31, (v >> 5 & 31) * 255 / 31, (v >> 10 & 31) * 255 / 31);
}
/* Colors first.. of a JASC palette file, counting from its first color. */
void pal_colors(const char *path, int first, int count, u16 *o) {
    const char *s = (const char *)fs_read(path).p;
    for (int line = 0; line < 3 + first; line++) s = skip_past(s, "\n");
    for (int i = 0; i < count; i++) {
        int r = parse_int(&s), g = parse_int(&s), b = parse_int(&s);
        o[i] = color(r, g, b);
    }
}

Image img_new(int w, int h) {
    Image i = { .w = w, .h = h, .pix = alloc((size_t)w * h) };
    return i;
}
Image img_crop(const Image *s, int x, int y, int w, int h) {
    Image d = *s;
    d.w = w, d.h = h, d.pix = alloc((size_t)w * h);
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++)
            if (x + i >= 0 && x + i < s->w && y + j >= 0 && y + j < s->h) d.pix[j*w + i] = s->pix[(y+j)*s->w + x + i];
    return d;
}
void img_paste(Image *d, const Image *s, int x, int y) {
    for (int j = 0; j < s->h; j++)
        for (int i = 0; i < s->w; i++)
            if (x + i >= 0 && x + i < d->w && y + j >= 0 && y + j < d->h) d->pix[(y+j)*d->w + x + i] = s->pix[j*s->w + i];
}

Objects objects_load(void) {
    Objects o;
    Data a = fs_read("build/objects.bin"), x = fs_read("build/objects.idx");
    o.archive = a.p, o.bytes = a.n, o.n = x.n / 20;
    o.r = alloc(o.n * sizeof *o.r);
    for (int i = 0; i < o.n; i++) {
        const u8 *p = x.p + 20 * i;
        o.r[i] = (Record){ get32(p), get32(p+4), get32(p+8), get16(p+12), get16(p+14), get16(p+16), 0 };
    }
    return o;
}
