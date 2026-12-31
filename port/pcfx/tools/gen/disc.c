/* What turns the converted data into disc tracks: FLAC decoding of the CD-DA
 * music, CD-ROM MODE1/2352 sector coding and the ZIP's CRC. */
#include "gen.h"

static u8 ecc_f[256], ecc_b[256];
static u32 edc_table[256], crc_table[8][256];

static void tables(void) {
    if (crc_table[0][1]) return;
    for (int i = 0; i < 256; i++) {
        int j = (i << 1) ^ (i & 0x80 ? 0x11d : 0);
        ecc_f[i] = j, ecc_b[i ^ j] = i;
        u32 c = i, d = i;
        for (int k = 0; k < 8; k++) c = c >> 1 ^ (c & 1 ? 0xd8018001 : 0), d = d >> 1 ^ (d & 1 ? 0xedb88320 : 0);
        edc_table[i] = c, crc_table[0][i] = d;
    }
    for (int i = 0; i < 256; i++)
        for (int t = 1; t < 8; t++) crc_table[t][i] = crc_table[t-1][i] >> 8 ^ crc_table[0][crc_table[t-1][i] & 255];
}

u32 crc32_of(const u8 *p, size_t n) {
    tables();
    u32 c = 0xffffffff;
    for (; n >= 8; p += 8, n -= 8) {
        u32 a = get32(p) ^ c, b = get32(p + 4);
        c = crc_table[7][a & 255] ^ crc_table[6][a >> 8 & 255] ^ crc_table[5][a >> 16 & 255] ^ crc_table[4][a >> 24]
          ^ crc_table[3][b & 255] ^ crc_table[2][b >> 8 & 255] ^ crc_table[1][b >> 16 & 255] ^ crc_table[0][b >> 24];
    }
    while (n--) c = crc_table[0][(c ^ *p++) & 255] ^ c >> 8;
    return ~c;
}

static void parity(u8 *s, int majors, int minors, int major_step, int minor_step, int out) {
    int size = majors * minors;
    for (int major = 0; major < majors; major++) {
        int at = (major >> 1) * major_step + (major & 1), a = 0, b = 0;
        for (int minor = 0; minor < minors; minor++) {
            int v = s[12 + at];
            at += minor_step;
            if (at >= size) at -= size;
            a = ecc_f[a ^ v];
            b ^= v;
        }
        a = ecc_b[ecc_f[a] ^ b];
        s[out + major] = a;
        s[out + major + majors] = a ^ b;
    }
}

static int bcd(int v) { return (v / 10) << 4 | v % 10; }

/* data: 2048 bytes per sector. first: the absolute frame of the first one. */
void mode1(const u8 *data, size_t sectors, u32 first, u8 *image) {
    tables();
    for (size_t n = 0; n < sectors; n++) {
        u8 *s = image + n * 2352;
        u32 at = first + n, edc = 0;
        memset(s, 0, 2352);
        memset(s + 1, 0xff, 10);
        s[12] = bcd(at / 4500), s[13] = bcd(at / 75 % 60), s[14] = bcd(at % 75), s[15] = 1;
        memcpy(s + 16, data + n * 2048, 2048);
        for (int i = 0; i < 2064; i++) edc = edc >> 8 ^ edc_table[(edc ^ s[i]) & 255];
        set32(s + 2064, edc);
        parity(s, 86, 24, 2, 86, 2076);
        parity(s, 52, 43, 86, 88, 2248);
    }
}

/* FLAC, 16-bit stereo as the site's tracks are. */
typedef struct { const u8 *p, *end; u64 bits; int count; } Bits;
static void fill(Bits *b) {
    while (b->count <= 56) {
        u64 byte = 0;
        if (b->p < b->end) byte = *b->p;
        b->p++;
        b->bits |= byte << (56 - b->count);
        b->count += 8;
    }
}
static u32 get(Bits *b, int n) {
    if (!n) return 0;
    fill(b);
    u32 v = b->bits >> (64 - n);
    b->bits <<= n, b->count -= n;
    return v;
}
static i32 get_signed(Bits *b, int n) { return n ? (i32)(get(b, n) << (32 - n)) >> (32 - n) : 0; }
static u32 get_unary(Bits *b) {
    u32 n = 0;
    for (;;) {
        fill(b);
        if (b->bits) break;
        n += b->count, b->count = 0;
        check(b->p < b->end + 8);
    }
    int z = __builtin_clzll(b->bits);
    b->bits <<= z, b->bits <<= 1, b->count -= z + 1;
    return n + z;
}

static void residual(Bits *b, i32 *o, int size, int order) {
    int method = get(b, 2);
    check(method < 2);
    int partitions = get(b, 4), n = size >> partitions, width = method ? 5 : 4;
    for (int part = 0, i = order; part < 1 << partitions; part++) {
        int k = get(b, width), stop = n * (part + 1);
        if (k == (1 << width) - 1) {
            int raw = get(b, 5);
            for (; i < stop; i++) o[i] = get_signed(b, raw);
        } else
            for (; i < stop; i++) {
                u32 v = get_unary(b) << k;
                v |= get(b, k);
                o[i] = (i32)(v >> 1) ^ -(i32)(v & 1);
            }
    }
}

static void subframe(Bits *b, i32 *o, int size, int depth) {
    check(!get(b, 1));
    int type = get(b, 6), wasted = 0;
    if (get(b, 1)) wasted = get_unary(b) + 1;
    depth -= wasted;
    if (type == 0) {
        i32 v = get_signed(b, depth);
        for (int i = 0; i < size; i++) o[i] = v;
    } else if (type == 1) {
        for (int i = 0; i < size; i++) o[i] = get_signed(b, depth);
    } else if (type >= 8 && type <= 12) {
        int order = type - 8;
        for (int i = 0; i < order; i++) o[i] = get_signed(b, depth);
        residual(b, o, size, order);
        for (int i = order; i < size; i++) {
            if (order == 1) o[i] += o[i-1];
            else if (order == 2) o[i] += 2*o[i-1] - o[i-2];
            else if (order == 3) o[i] += 3*o[i-1] - 3*o[i-2] + o[i-3];
            else if (order == 4) o[i] += 4*o[i-1] - 6*o[i-2] + 4*o[i-3] - o[i-4];
        }
    } else {
        check(type >= 32);
        int order = (type & 31) + 1, coef[32];
        for (int i = 0; i < order; i++) o[i] = get_signed(b, depth);
        int precision = get(b, 4) + 1, shift = get_signed(b, 5);
        check(shift >= 0);
        for (int i = 0; i < order; i++) coef[i] = get_signed(b, precision);
        residual(b, o, size, order);
        for (int i = order; i < size; i++) {
            i64 sum = 0;
            for (int k = 0; k < order; k++) sum += (i64)coef[k] * o[i-1-k];
            o[i] += (i32)(sum >> shift);
        }
    }
    if (wasted)
        for (int i = 0; i < size; i++) o[i] = (i32)((u32)o[i] << wasted);
}

/* Writes at most capacity bytes of little endian samples; returns the count. */
size_t flac_decode(const u8 *p, size_t n, u8 *o, size_t capacity) {
    check(n > 8 && !memcmp(p, "fLaC", 4));
    size_t at = 4;
    for (int last = 0; !last;) {
        check(at + 4 <= n);
        last = p[at] & 0x80;
        at += 4 + (p[at+1] << 16 | p[at+2] << 8 | p[at+3]);
    }
    static i32 block[2][65536];
    size_t written = 0;
    while (at + 2 <= n) {
        Bits b = { p + at, p + n, 0, 0 };
        check(get(&b, 15) == 0x7ffc); /* sync and reserved bit */
        get(&b, 1);
        int size_code = get(&b, 4), rate_code = get(&b, 4), channels = get(&b, 4), depth_code = get(&b, 3);
        get(&b, 1);
        check((channels == 1 || channels >= 8) && channels <= 10 && (depth_code == 4 || depth_code == 0));
        /* The frame or sample number, coded as UTF-8 is. */
        u32 lead = get(&b, 8);
        for (u32 m = 0x40; lead & 0x80 && lead & m; m >>= 1) get(&b, 8);
        int size = size_code == 1 ? 192 : size_code <= 5 ? 576 << (size_code - 2) : size_code == 6 ? (int)get(&b, 8) + 1
                 : size_code == 7 ? (int)get(&b, 16) + 1 : 256 << (size_code - 8);
        if (rate_code == 12) get(&b, 8);
        else if (rate_code > 12) get(&b, 16);
        get(&b, 8); /* header CRC */
        /* The side channel has one more bit. */
        subframe(&b, block[0], size, 16 + (channels == 9));
        subframe(&b, block[1], size, 16 + (channels == 8 || channels == 10));
        check(written + (size_t)size*4 <= capacity);
        for (int i = 0; i < size; i++) {
            i32 l = block[0][i], r = block[1][i];
            if (channels == 8) r = l - r;
            else if (channels == 9) l = l + r;
            else if (channels == 10) {
                i32 mid = (i32)((u32)l << 1) | (r & 1), side = r;
                l = (mid + side) >> 1, r = (mid - side) >> 1;
            }
            set16(o + written, l), set16(o + written + 2, r), written += 4;
        }
        /* Padding to a byte, then the frame's CRC. */
        size_t consumed = (size_t)(b.p - (p + at)) * 8 - b.count;
        at += (consumed + 7) / 8 + 2;
    }
    return written;
}
