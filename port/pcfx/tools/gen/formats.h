/* What the packer and the in-browser restore share. */
#include "gen.h"

enum { RAW, JASC, TABLE, PNG4, PNGL };
/* Three table kinds: which text a converter looks for. */
enum { TABLE_DUSK, TABLE_GLOW };

/* How the decomp's extractors widened a 5-bit channel to 8 bits. */
static inline int expand(int mode, int c) {
    return mode == 0 ? c << 3 : mode == 1 ? c * 255 / 31 : mode == 2 ? c << 3 | c >> 2 : (c * 255 + 15) / 31;
}
static inline void jasc_text(const u8 *words, int n, int mode, Buf *o) {
    putf(o, "JASC-PAL\r\n0100\r\n%d\r\n", n);
    for (int i = 0; i < n; i++) {
        int w = get16(words + 2*i);
        putf(o, "%d %d %d\r\n", expand(mode, w & 31), expand(mode, w >> 5 & 31), expand(mode, w >> 10 & 31));
    }
}

/* TARGET as copies from SOURCE: triples {literal bytes, copy bytes, offset}. */
static inline void apply(Data ops, Data lit, const u8 *source, size_t source_bytes, Buf *o) {
    size_t at = 0;
    for (size_t i = 0; i + 12 <= ops.n; i += 12) {
        u32 literal = get32(ops.p + i), size = get32(ops.p + i + 4), offset = get32(ops.p + i + 8);
        check(at + literal <= lit.n && (u64)offset + size <= source_bytes);
        put(o, lit.p + at, literal);
        put(o, source + offset, size);
        at += literal;
    }
}

/* The GBA's run-length stream at data[at]. */
static inline void unrl(const u8 *data, size_t bytes, size_t at, Buf *o) {
    check(at + 4 <= bytes);
    size_t size = get32(data + at) >> 8, start = o->n;
    at += 4;
    while (o->n - start < size) {
        int flag = data[at], count = (flag & 127) + (flag & 128 ? 3 : 1);
        check(at + 1 + (flag & 128 ? 1 : count) <= bytes);
        if (flag & 128)
            for (int k = 0; k < count; k++) put8(o, data[at+1]);
        else put(o, data + at + 1, count);
        at += flag & 128 ? 2 : 1 + count;
    }
    o->n = start + size;
}

/* The numbers in a generated header, as the compiler lays them out. */
static inline void header_arrays(const char *text, Buf *o) {
    const char *s = text;
    while ((s = find(s, "="))) {
        const char *p = s + 1;
        while (*p == ' ' || *p == '\n' || *p == '\t') p++;
        s++;
        if (*p != '{') continue;
        const char *end = find(p + 1, "};");
        check(end);
        for (int width = 2; width <= 4; width += 2) {
            const char *q = p + 1;
            i64 v;
            while (next_number(&q, end, &v))
                for (int b = 0; b < width; b++) put8(o, (u64)v >> 8*b);
        }
        s = end + 2;
    }
}

/* Containers: {u32 name length, name, u32 length, bytes}... */
static inline Data section(Data box, const char *name) {
    size_t n = strlen(name);
    for (size_t at = 0; at + 4 <= box.n;) {
        u32 len = get32(box.p + at);
        const u8 *key = box.p + at + 4;
        u32 size = get32(key + len);
        if (len == n && !memcmp(key, name, n)) return (Data){ key + len + 4, size };
        at += 8 + len + size;
    }
    die(fmt("the bundle has no %s", name));
}
static inline void add_section(Buf *box, const char *name, const void *p, size_t n) {
    put32(box, strlen(name)), puts_(box, name), put32(box, n), put(box, p, n);
}

void sha1_hex(const u8 *p, size_t n, char out[41]);
