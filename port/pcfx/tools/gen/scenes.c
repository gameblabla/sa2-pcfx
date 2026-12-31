/* Every ending and message scene as one bank per scene.
 *
 * A bank holds the scene's sprite art in the actors.bin format, then all its
 * backgrounds. One CD read serves the whole scene, so the staff roll's CD track
 * plays on while the slides change. */
#include "gen.h"

#define PI 3.14159265358979323846
#define CHARACTERS 5
#define WINDOW 0x54000        /* level_start's act window */
#define SPECIAL_FLOOR 0x47800 /* FLOOR_OFFSET in special.h */
#define POSE_KEY 0x40000000
#define POSE_STEP 4           /* Fields per baked pose of the jump towards the camera */
#define FULL_SIZE 2           /* Its place in both size lists */
#define MIRRORED 1            /* ObjectFrame.mirror */
#define SPECIAL_BLOCKS 760    /* Patterns in sprites larger than 16x16 */
#define SKY_ROWS 13
#define SKY_LINES 100
#define ANIMS 2048

/* Sprite sizes baked for the floor's perspective, in pixels, largest first. The
 * GBA scales by any amount, from 1/5 at the horizon. The nearer floor below its
 * picture goes up to 1.6. The steps are small enough not to pop. */
static const int ROBOT_SIZES[] = { 98, 80, 64, 54, 46, 38, 32, 26, 22, 18, 16, 14 };
static const int RING_SIZES[] = { 24, 20, 16, 13, 10, 8, 6, 4 };

typedef struct { int id; char name[96]; } Tilemap;
static Tilemap tm[1024];
static int ntm;

static void tilemaps(void) {
    const char *s = (const char *)fs_read("../../include/constants/sa2/tilemaps.h").p;
    while (*s) {
        const char *next = skip_past(s, "\n");
        if (!__builtin_strncmp(s, "#define", 7)) {
            const char *p = s + 7;
            while (*p == ' ' || *p == '\t') p++;
            if (!__builtin_strncmp(p, "TM_", 3)) {
                p += 3;
                int n = 0;
                check(ntm < 1024);
                while (*p != ' ' && *p != '\t' && *p != '\n' && n < 95) tm[ntm].name[n++] = *p++;
                while (*p == ' ' || *p == '\t') p++;
                if (*p >= '0' && *p <= '9') tm[ntm].id = parse_int(&p), tm[ntm++].name[n] = 0;
            }
        }
        s = next;
    }
}

/* Full-name match of a pattern made of literals, (a|b) groups, \d+ and .* */
static int match(const char *pattern, const char *end, const char *name, const char *rest, const char *rest_end) {
    while (pattern < end) {
        if (*pattern == '(') {
            const char *close = pattern;
            while (*close != ')') close++;
            for (const char *a = pattern + 1; a <= close;) {
                const char *b = a;
                while (*b != '|' && *b != ')') b++;
                const char *n = name;
                const char *q = a;
                while (q < b && *q == *n) q++, n++;
                if (q == b && match(close + 1, end, n, rest, rest_end)) return 1;
                a = b + 1;
            }
            return 0;
        }
        if (pattern[0] == '.' && pattern[1] == '*') {
            for (const char *n = name;; n++) {
                if (match(pattern + 2, end, n, rest, rest_end)) return 1;
                if (!*n) return 0;
            }
        }
        if (pattern[0] == '\\') { /* \d+ */
            if (*name < '0' || *name > '9') return 0;
            while (*name >= '0' && *name <= '9') name++;
            pattern += 3;
            continue;
        }
        if (*pattern != *name) return 0;
        pattern++, name++;
    }
    return !*name;
}

static int screen_index(const char *h, int id) {
    const char *at = find(h, fmt("[%d] = { ", id));
    if (!at) return -1;
    at = skip_past(at, "{ ");
    return parse_int(&at);
}

/* Appends the ids of the tilemaps matching any top-level alternative. */
static void ids(const char *screens_h, const char *pattern, Ints *o) {
    int found = 0;
    for (int i = 0; i < ntm; i++) {
        int depth = 0, hit = 0;
        const char *a = pattern;
        for (const char *p = pattern;; p++) {
            if (*p == '(') depth++;
            if (*p == ')') depth--;
            if (!*p || (*p == '|' && !depth)) {
                hit |= match(a, p, tm[i].name, 0, 0);
                a = p + 1;
            }
            if (!*p) break;
        }
        if (hit && screen_index(screens_h, tm[i].id) >= 0) push(o, tm[i].id), found++;
    }
    if (!found) die(fmt("no tilemap %s", pattern));
}
static int tm_id(const char *name) {
    for (int i = 0; i < ntm; i++)
        if (!memcmp(tm[i].name, name, strlen(name) + 1)) return tm[i].id;
    die(fmt("no tilemap %s", name));
}

/* Drop unused palette lines and the sector padding. */
static void background(const u8 *archive, int sector, Buf *o) {
    const u8 *d = archive + sector*2048;
    int w = get32(d), h = get32(d+4), depth = get32(d+8), size = get32(d+12), used = 0;
    check(w <= 32 && h <= 64 && size + depth*8 <= 0x8000);
    if (depth == 8) used = 0xffff;
    else
        for (int i = 0; i < w*h; i++) used |= 1 << (get16(d + 544 + 2*i) >> 12);
    put16(o, w), put16(o, h), put16(o, depth), put16(o, used), put32(o, size);
    for (int i = 0; i < 16; i++)
        if (used >> i & 1) put(o, d + 32 + i*32, 32);
    put(o, d + 544, w*h*2);
    zeros(o, -(w*h*2) & 3);
    put(o, d + 544 + w*h*2, size);
}

typedef struct { u8 *pix; int w, h; } Grey;

static Grey pixels(const Sprite *r, const u8 *objects) {
    u8 *cells = cell_pixels(objects + r->off + 32, r->w, r->h);
    int pw = (r->w + 15) / 16 * 16;
    Grey g = { alloc((size_t)r->w * r->h), r->w, r->h };
    for (int y = 0; y < r->h; y++) memcpy(g.pix + y*r->w, cells + y*pw, r->w);
    return g;
}

/* 16x16 cells with their planes as 16 words each. */
static void cells_of(Grey g, Buf *o) {
    for (int cy = 0; cy < g.h; cy += 16)
        for (int cx = 0; cx < g.w; cx += 16) {
            u16 words[64] = {0};
            for (int y = 0; y < 16 && cy + y < g.h; y++)
                for (int x = 0; x < 16 && cx + x < g.w; x++) {
                    int v = g.pix[(cy+y)*g.w + cx + x];
                    for (int p = 0; p < 4; p++) words[p*16 + y] |= (v >> p & 1) << (15 - x);
                }
            for (int i = 0; i < 64; i++) put16(o, words[i]);
        }
}

/* PIL's rotate() by nearest neighbor, keeping the size. */
static double round15(double v) { return m_round(v * 1e15) / 1e15; }
static Grey rotate_pil(Grey s, double degrees) {
    Grey d = { alloc((size_t)s.w * s.h), s.w, s.h };
    double angle = degrees - 360 * m_floor(degrees / 360);
    if (angle == 0) { memcpy(d.pix, s.pix, (size_t)s.w * s.h); return d; }
    if (angle == 180 || (s.w == s.h && (angle == 90 || angle == 270))) {
        for (int y = 0; y < s.h; y++)
            for (int x = 0; x < s.w; x++)
                d.pix[y*s.w + x] = angle == 180 ? s.pix[(s.h-1-y)*s.w + s.w-1-x]
                    : angle == 90 ? s.pix[x*s.w + s.w-1-y] : s.pix[(s.h-1-x)*s.w + y];
        return d;
    }
    double a = -(angle * (PI / 180.0));
    double m[6] = { round15(m_cos(a)), round15(m_sin(a)), 0, round15(-m_sin(a)), round15(m_cos(a)), 0 };
    double cx = s.w / 2.0, cy = s.h / 2.0;
    double tx = m[0] * -cx + m[1] * -cy + m[2], ty = m[3] * -cx + m[4] * -cy + m[5];
    m[2] = tx + cx, m[5] = ty + cy;
    int fix[6];
    for (int i = 0; i < 6; i++) {
        double v = m[i];
        if (i == 2) v += m[0]*0.5 + m[1]*0.5;
        if (i == 5) v += m[3]*0.5 + m[4]*0.5;
        fix[i] = (int)m_floor(v * 65536.0 + 0.5);
    }
    for (int y = 0; y < s.h; y++) {
        int xx = fix[2] + fix[1]*y, yy = fix[5] + fix[4]*y;
        for (int x = 0; x < s.w; x++, xx += fix[0], yy += fix[3]) {
            int sx = xx >> 16, sy = yy >> 16;
            if (sx >= 0 && sx < s.w && sy >= 0 && sy < s.h) d.pix[y*s.w + x] = s.pix[sy*s.w + sx];
        }
    }
    return d;
}

typedef struct { Sprite *r; int n, cap; } Sprites;
static void add(Sprites *s, Sprite r) {
    if (s->n == s->cap) {
        Sprite *q = alloc((s->cap = s->cap*2 + 256) * sizeof *q);
        if (s->n) memcpy(q, s->r, s->n * sizeof *q);
        s->r = q;
    }
    s->r[s->n++] = r;
}

/* Bake the growing spin of final_ending_land.c, one pose per four fields.
 *
 * The GBA counts 70 fields down. The first 21 grow by 8 and turn by 20 of 1024,
 * the rest grow by 4 and turn by 3. Poses are looked up by rotation. */
static void jump_poses(const Sprite *frames, int nframes, const u8 *objects, Sprites *records, Buf *art, Ints *lookup) {
    int scale = 0x100, turn = 0, turns[70], scales[70], k = 0, n = 0;
    for (int left = 69; left >= 0; left--, k++) {
        if (left < 0x32) scale += 4, turn += 3;
        else scale += 8, turn += 0x14;
        turns[k] = turn, scales[k] = scale;
    }
    lookup->n = 0;
    for (int i = POSE_STEP/2; i < 70; i += POSE_STEP, n++) {
        turn = turns[i], scale = scales[i];
        Grey source = pixels(&frames[imin(n, nframes-1)], objects);
        int most = imax(source.w, source.h);
        int size = imin(2*most, (int)((double)(most*scale) / 256 * 1.42) + 2);
        size = (size + 15) & ~15;
        Grey o = { alloc((size_t)size * size), size, size };
        double a = turn * 2 * PI / 1024, c = m_cos(a) * 256 / scale, s = m_sin(a) * 256 / scale;
        for (int y = 0; y < size; y++)
            for (int x = 0; x < size; x++) {
                double dx = x + .5 - size/2.0, dy = y + .5 - size/2.0;
                double sx = c*dx - s*dy + source.w/2.0, sy = s*dx + c*dy + source.h/2.0;
                if (0 <= sx && sx < source.w && 0 <= sy && sy < source.h) o.pix[y*size + x] = source.pix[(int)sy*source.w + (int)sx];
            }
        add(records, (Sprite){ POSE_KEY + n, art->n, size*size/2, -1, size, size });
        put(art, objects + frames[0].off, 32);
        cells_of(o, art);
        push(lookup, turn >> 2);
    }
}

/* Unscaled sprites, as the player's shadow, look for pose 0: full size. */
static u32 pose_key(int n) { return (u32)(n == FULL_SIZE ? 0 : n + (n < FULL_SIZE)) << 20; }

typedef struct { u32 key, twin; } Mirror;

/* Split both ring strips at their four-tile animation offsets. The robot, rings
 * and shadows share inverse scale matrices in OAM. Returns the poses and the
 * pairs of robot poses that mirror each other. */
static void special_poses(const Sprite *records, int n, const u8 *objects, size_t bytes, Sprites *poses,
                          Buf *art, Mirror *mirrors, int *nmirrors) {
    put(art, objects, bytes);
    u32 robot_key[1024];
    Grey robots[1024];
    int nrobots = 0;
    for (int i = 0; i < n; i++) {
        const Sprite *r = &records[i];
        int w = r->w, h = r->h, anim = r->anim;
        if (anim == 890) {
            Grey arrow = pixels(r, objects);
            for (int k = 1; k < 16; k++) {
                Buf data = {0};
                cells_of(rotate_pil(arrow, -22.5 * k), &data);
                add(poses, (Sprite){ r->key + (k << 20), art->n, data.n, -1, w, h });
                put(art, objects + r->off, 32);
                put(art, data.p, data.n);
            }
            continue;
        }
        if (anim != 882 && anim != 883 && anim != 884 && anim != 891) continue;
        if (anim == 882 && w != 16) continue; /* Unused small ring strips. */
        Grey sheet = pixels(r, objects);
        int height = anim == 882 ? 16 : h;
        const int *sizes = anim == 883 ? ROBOT_SIZES : RING_SIZES;
        int nsizes = anim == 883 ? 12 : 8, full = anim == 883 ? 64 : 16;
        if (anim == 883) {
            /* The frame that this one mirrors, but for a few retouched pixels. */
            int twin = -1;
            for (int t = 0; t < nrobots && twin < 0; t++) {
                Grey o = robots[t];
                if (o.w != w || o.h != h) continue;
                int differ = 0;
                for (int y = 0; y < h; y++)
                    for (int x = 0; x < w; x++) differ += sheet.pix[y*w + w-1-x] != o.pix[y*w + x];
                if (differ <= 64) twin = t;
            }
            if (twin < 0) check(nrobots < 1024), robot_key[nrobots] = r->key, robots[nrobots++] = sheet;
            else {
                for (int k = 0; k < nsizes; k++)
                    mirrors[(*nmirrors)++] = (Mirror){ r->key + pose_key(k), robot_key[twin] + pose_key(k) };
                continue;
            }
        }
        for (int top = 0; top < h; top += height) {
            for (int k = 0; k < nsizes; k++) {
                int sw = imax(1, w*sizes[k]/full), sh = imax(1, height*sizes[k]/full);
                Grey scaled = { alloc((size_t)sw * sh), sw, sh };
                double xs = (double)w / sw, ys = (double)height / sh, yo = ys * 0.5;
                for (int y = 0; y < sh; y++, yo += ys) {
                    double xo = xs * 0.5;
                    for (int x = 0; x < sw; x++, xo += xs) {
                        int sy = top + (int)yo;
                        scaled.pix[y*sw + x] = sy < h ? sheet.pix[sy*w + (int)xo] : 0;
                    }
                }
                Buf data = {0};
                cells_of(scaled, &data);
                add(poses, (Sprite){ r->key + top/4 + pose_key(k), art->n, data.n, -1, sw, sh });
                put(art, objects + r->off, 32);
                put(art, data.p, data.n);
            }
        }
    }
}

typedef struct { u32 key; const u8 *entry; u32 twin_key; int mirrored; } Dir;
static int by_key(i32 a, i32 b, void *ctx) {
    const Dir *d = ctx;
    return d[a].key < d[b].key ? -1 : d[a].key > d[b].key;
}

/* Give each mirrored pose a directory entry on its twin's pieces. */
static void add_mirrors(const Buf *bank, const Mirror *mirrors, int nmirrors, Buf *o) {
    int frames = get32(bank->p), n = 0;
    Map entries = {0};
    Dir *d = alloc((size_t)(frames + nmirrors) * sizeof *d);
    for (int i = 0; i < frames; i++) {
        const u8 *e = bank->p + 16 + 12*i;
        u32 key = get32(e);
        int at = map_add(&entries, &key, 4, n);
        if (at == n) n++;
        d[at] = (Dir){ key, e, 0, 0 };
    }
    for (int i = 0; i < nmirrors; i++) {
        int twin = map_find(&entries, &mirrors[i].twin, 4);
        check(twin >= 0);
        const u8 *e = d[twin].entry;
        int at = map_add(&entries, &mirrors[i].key, 4, n);
        if (at == n) n++;
        d[at] = (Dir){ mirrors[i].key, e, 0, 1 };
    }
    i32 *order = alloc(n * sizeof *order);
    for (int i = 0; i < n; i++) order[i] = i;
    sort(order, n, by_key, d);
    put32(o, n);
    put(o, bank->p + 4, 12);
    for (int i = 0; i < n; i++) {
        const Dir *x = &d[order[i]];
        put32(o, x->key);
        put(o, x->entry + 4, 6);
        put16(o, x->mirrored ? MIRRORED : get16(x->entry + 10));
    }
    put(o, bank->p + 16 + frames*12, bank->n - 16 - frames*12);
}

/* One zone's palette, KING floor map and characters, and its sky as a VDC map
 * and characters. The sky ends in the middle of its last row. */
static void special_zone(const u8 *screens, int floor, int sky, Buf *o, int *nchars, int *ntiles) {
    const u8 *d = screens + floor*2048;
    int size = get32(d+12);
    check(get32(d) == 128 && get32(d+4) == 128 && get32(d+8) == 8);
    u8 palette[512];
    memcpy(palette, d + 32, 512);
    const u8 *chars = d + 544;
    int chars_bytes = 32768 + size;
    d = screens + sky*2048;
    check(get32(d) == 32 && get32(d+4) == 32 && get32(d+8) == 4);
    const u8 *entries = d + 544;
    for (int i = 0; i < 1024; i++) {
        int line = get16(entries + 2*i) >> 12;
        memcpy(palette + line*32, d + 32 + line*32, 32);
    }
    set16(palette, 0x0088);
    Map tiles = {0};
    u8 zero[32] = {0};
    map_add(&tiles, zero, 32, 0);
    Buf sky_map = {0};
    for (int y = 0; y < SKY_ROWS; y++)
        /* The first row of the GBA's map is above the picture. */
        for (int x0 = 0; x0 < 32; x0++) {
            int entry = get16(entries + 2*((y+1)*32 + x0));
            const u8 *words = d + 544 + 2048 + (entry & 4095)*32;
            int tile[16] = {0};
            for (int line = 0; line < imin(8, SKY_LINES - y*8); line++)
                for (int x = 0; x < 8; x++) {
                    int v = get16(words + 2*(line*2 + x/4)) >> (12 - x%4*4) & 15;
                    check(v); /* the floor would show through the sky */
                    for (int p = 0; p < 4; p++) tile[line + p/2*8] |= (v >> p & 1) << (7 - x + p%2*8);
                }
            u8 packed[32];
            for (int i = 0; i < 16; i++) set16(packed + 2*i, tile[i]);
            put16(&sky_map, (entry & 0xf000) | map_add(&tiles, packed, 32, 0));
        }
    put(o, palette, 512);
    put(o, chars, chars_bytes);
    put(o, sky_map.p, sky_map.n);
    for (int i = 0; i < tiles.n; i++) put(o, tiles.e[i].key, 32);
    *nchars = chars_bytes - 32768, *ntiles = tiles.n;
}

typedef struct { u8 *selected; Ints maps; } Scene;

static int near_first(i32 a, i32 b, void *ctx) {
    const Sprite *r = ctx;
    /* key is (not near, emerald, key) */
    int na = r[a].w < 64, nb = r[b].w < 64;
    u32 ka = r[a].key, kb = r[b].key;
    int ea = r[a].anim >= 1066 && r[a].anim < 1072, eb = r[b].anim >= 1066 && r[b].anim < 1072;
    (void)na, (void)nb;
    return ea != eb ? ea - eb : ka < kb ? -1 : ka > kb;
}

static int ascending(i32 a, i32 b, void *ctx) { (void)ctx; return a - b; }

void gen_scenes(void) {
    Data screens = fs_read("build/screens.bin");
    const char *sh = (const char *)fs_read("build/screens.h").p;
    Objects objects = objects_load();
    Sprite *records = alloc(objects.n * sizeof *records);
    for (int i = 0; i < objects.n; i++) {
        const Record *r = &objects.r[i];
        records[i] = (Sprite){ r->key, r->off, r->size, r->anim, r->w, r->h };
    }
    tilemaps();
    Scene scenes[32];
    int n = 0;
#define SCENE() (scenes[n] = (Scene){ alloc(ANIMS), {0} }, &scenes[n++])
#define SELECT(s, ...) do { const int v[] = { __VA_ARGS__ }; \
        for (unsigned i_ = 0; i_ < sizeof v / sizeof *v; i_++) (s)->selected[v[i_]] = 1; } while (0)
#define SPAN(s, lo, hi) do { for (int i_ = lo; i_ < hi; i_++) (s)->selected[i_] = 1; } while (0)
    Ints credits = {0};
    ids(sh, "CREDITS_\\d+", &credits);
    ids(sh, "CREDITS_COPYRIGHT|CREDITS_PRESENTED_BY_SEGA", &credits);
    for (int ch = 0; ch < CHARACTERS; ch++) {
        Scene *s = SCENE();
        SELECT(s, 823, 815, 817, 816, 790, 907, 908, 785+ch);
        ids(sh, "CUTSCENE_FINAL_ENDING_FALL_.*", &s->maps);
    }
    for (int ch = 0; ch < CHARACTERS; ch++) {
        Scene *s = SCENE();
        static const int by_ch[] = { 804, 808, 806, 805, 807 };
        SELECT(s, 765+ch, 91*ch, 771+ch, 776+ch, by_ch[ch], 782, 783, 784, 770,
               526, 517, 516, 524, 781, 457, 455, 460, 465, 462, 459, 809);
        ids(sh, "CUTSCENE_FINAL_ENDING_LAND_.*", &s->maps);
    }
    Scene *s = SCENE();
    SPAN(s, 818, 825); SPAN(s, 791, 800);
    ids(sh, "CUTSCENE_POST_EXTRA_BOSS_BG", &s->maps);
    s = SCENE();
    for (int i = 0; i < credits.n; i++) push(&s->maps, credits.v[i]);
    ids(sh, "CREDITS_SA2_LOGO_(JP|EN)|STORYFRAME_.*_SEPIA", &s->maps);
    s = SCENE();
    SELECT(s, 781, 829);
    for (int i = 0; i < credits.n; i++) push(&s->maps, credits.v[i]);
    ids(sh, "STORYFRAME_SONIC_(CATCHES|FINDS|PATS|LEAVES)_.*|STORYFRAME_CREAM_(HUGS|TAILS|CHEESE)_.*", &s->maps);
    s = SCENE();
    SELECT(s, 1075, 810);
    ids(sh, "COLLECT_ALL_.*|UNLOCKED_.*", &s->maps);

    Sprites scaled = {0};
    Buf special_art = {0};
    Mirror *mirrors = alloc(8192 * sizeof *mirrors);
    int nmirrors = 0;
    special_poses(records, objects.n, objects.archive, objects.bytes, &scaled, &special_art, mirrors, &nmirrors);
    int special_first = n;
    const char *p = skip_past((const char *)fs_read("../../src/game/sa2/special_stage/data.c").p, "gUnknown_080DF2F8[] = {");
    const char *end = skip_past(p, "};");
    for (int ch = 0; ch < 5; ch++) {
        s = SCENE();
        const char *stop = find(p, "SPRITE_ARRAY_END");
        if (!stop || stop > end) stop = end;
        for (; p < stop; p++)
            if (p[0] == '{' && p[1] == ' ') {
                const char *q = p + 2;
                if (*q >= '0' && *q <= '9') {
                    int v = parse_int(&q);
                    if (*q == ',') s->selected[v] = 1;
                }
            }
        p = stop + 16;
        SPAN(s, 882, 896); SPAN(s, 1066, 1072);
        s->selected[1119] = s->selected[1121] = 1;
        push(&s->maps, 139);
    }
#undef SCENE

    int jump_min = 0, jump_max = 0, njump = 0;
    for (int i = 0; i < objects.n; i++)
        if (records[i].anim >= 776 && records[i].anim < 781) {
            if (!njump) jump_min = records[i].key;
            check((int)records[i].key == jump_min + 64*njump);
            jump_max = records[i].key, njump++;
        }
    Buf archive = {0}, directory = {0};
    Ints lookup = {0};
    for (int k = 0; k < n; k++) {
        u8 *selected = scenes[k].selected;
        const u8 *art = objects.archive;
        int special = k >= special_first;
        Sprites entries = {0};
        for (int i = 0; i < objects.n; i++) {
            int a = records[i].anim;
            if (!selected[a] || (special && (a == 882 || a == 883 || a == 884 || a == 891))) continue;
            add(&entries, records[i]);
        }
        if (special) {
            /* The first patterns stay in VDC1. A robot that turns close by would
             * otherwise bring more at once than a field has time for. The
             * results' emeralds stand still and come last. add_mirrors() sorts
             * the directory. */
            u8 *near = alloc(scaled.n + 1);
            Map near_keys = {0};
            for (int i = 0; i < scaled.n; i++)
                if (scaled.r[i].w >= 64) map_add(&near_keys, &scaled.r[i].key, 4, 0);
            for (int i = 0; i < scaled.n; i++) add(&entries, scaled.r[i]);
            (void)near;
            Sprites sorted = {0};
            i32 *order = alloc(entries.n * sizeof *order);
            for (int pass = 0; pass < 2; pass++) {
                int m = 0;
                for (int i = 0; i < entries.n; i++)
                    if ((map_find(&near_keys, &entries.r[i].key, 4) < 0) == pass) order[m++] = i;
                sort(order, m, near_first, entries.r);
                for (int i = 0; i < m; i++) add(&sorted, entries.r[order[i]]);
            }
            entries = sorted;
            selected[ANIMS-1] = 1;
            art = special_art.p;
        }
        if (k >= 5 && k < 10) {
            int anim = 776 + k - 5, nframes = 0;
            Sprite *frames = alloc(entries.n * sizeof *frames);
            Sprites rest = {0}, poses = {0};
            Buf extra = {0};
            for (int i = 0; i < entries.n; i++)
                if (entries.r[i].anim == anim) frames[nframes++] = entries.r[i];
                else add(&rest, entries.r[i]);
            jump_poses(frames, nframes, objects.archive, &poses, &extra, &lookup);
            for (int i = 0; i < poses.n; i++) {
                poses.r[i].off += objects.bytes;
                add(&rest, poses.r[i]);
            }
            Buf joined = {0};
            put(&joined, objects.archive, objects.bytes);
            put(&joined, extra.p, extra.n);
            art = joined.p;
            entries = rest;
            selected[ANIMS-1] = 1;
        }
        Buf bank = {0};
        BankSizes z = make_bank(selected, entries.r, entries.n, art, special ? SPECIAL_BLOCKS : 256, &bank);
        if (special) {
            Buf m = {0};
            add_mirrors(&bank, mirrors, nmirrors, &m);
            align(&m, 2048);
            bank = m;
            z.desc += nmirrors * 12;
        }
        /* The special stages' characters stay in RAM. Eleven bits number them. */
        check(z.desc <= 15360 && z.palettes <= 32 && z.patterns <= (special ? 2048 : 1728));
        Ints maps = scenes[k].maps;
        sort(maps.v, maps.n, ascending, 0);
        int count = 0;
        for (int i = 0; i < maps.n; i++)
            if (!count || maps.v[count-1] != maps.v[i]) maps.v[count++] = maps.v[i];
        int at = 4 + 8*count;
        Buf table = {0}, body = {0};
        put32(&table, count);
        for (int i = 0; i < count; i++) {
            Buf data = {0};
            int sector = screen_index(sh, maps.v[i]);
            check(sector >= 0);
            background(screens.p, sector, &data);
            zeros(&data, -data.n & 3);
            put32(&table, maps.v[i]), put32(&table, at + body.n);
            put(&body, data.p, data.n);
        }
        Buf record = {0};
        put(&record, bank.p, bank.n);
        put(&record, table.p, table.n);
        put(&record, body.p, body.n);
        align(&record, 2048);
        check(record.n <= WINDOW && (!special || record.n <= SPECIAL_FLOOR));
        putf(&directory, "    { %d, %d, %d },\n", (int)(archive.n / 2048), (int)record.n, (int)bank.n);
        put(&archive, record.p, record.n);
        say("scene %d: %d KiB, sprites desc=%d pals=%d pats=%d, %d maps", k, (int)(record.n / 1024), z.desc, z.palettes, z.patterns, count);
    }

    Buf zones = {0};
    int most_tiles = 0;
    for (int zone = 1; zone < 8; zone++) {
        Buf record = {0};
        int chars, tiles;
        special_zone(screens.p, screen_index(sh, tm_id(fmt("SPECIAL_STAGE_%d", zone))),
                     screen_index(sh, tm_id(fmt("SPECIAL_STAGE_%d_BG", zone))), &record, &chars, &tiles);
        align(&record, 2048);
        check(record.n <= WINDOW - SPECIAL_FLOOR);
        putf(&zones, "    { %d, %d, %d, %d },\n", (int)(archive.n / 2048), (int)record.n, chars, tiles);
        most_tiles = imax(most_tiles, tiles);
        put(&archive, record.p, record.n);
        say("special stage %d: %d KiB, %d sky tiles", zone, (int)(record.n / 1024), tiles);
    }

    /* Palettes the scenes write by hand. */
    const char *land = (const char *)fs_read("../../src/game/sa2/cutscenes/final_ending_land.c").p;
    const char *q = skip_past(land, "gUnknown_080E1AF4[0x10] = {"), *qe = skip_past(q, "}");
    Ints dusk = {0}, glow_bytes = {0}, glow = {0};
    i64 v;
    while (next_number(&q, qe, &v)) push(&dusk, v);
    const char *extra = (const char *)fs_read("../../src/game/sa2/cutscenes/extra_ending_fall.c").p;
    q = skip_past(extra, "gUnknown_080E15C8[][0x20] = {"), qe = skip_past(q, "\n};");
    while (q < qe)
        if (*q >= '0' && *q <= '9') {
            int x = 0;
            while (*q >= '0' && *q <= '9') x = x*10 + *q++ - '0';
            push(&glow_bytes, x);
        } else q++;
    for (int i = 0; i + 1 < glow_bytes.n; i += 2) push(&glow, glow_bytes.v[i] | glow_bytes.v[i+1] << 8);
    check(dusk.n == 16 && glow.n % 16 == 0);

    Buf h = {0};
    puts_(&h, "static const struct { unsigned sector, bytes, sprites; } scenes[] = {\n");
    put(&h, directory.p, directory.n);
    putf(&h, "};\nenum { SCENE_SPECIAL = %d };\nenum { SCENE_POSE_KEY = %d };\n", special_first, POSE_KEY);
    puts_(&h, "static const struct { unsigned sector, bytes, chars, tiles; } special_zones[] = {\n");
    put(&h, zones.p, zones.n);
    putf(&h, "};\nenum { POSE_FULL_SIZE = %d };\n", FULL_SIZE);
    putf(&h, "enum { SPECIAL_SKY_ROWS = %d, SPECIAL_SKY_TILES = %d };\n", SKY_ROWS, most_tiles);
    for (int k = 0; k < 2; k++) {
        const int *sizes = k ? RING_SIZES : ROBOT_SIZES;
        int count = k ? 8 : 12, full = k ? 16 : 64;
        putf(&h, "static const unsigned short %s[] = { ", k ? "ring_bounds" : "robot_bounds");
        /* The inverse scales (8.8) at which the next smaller size takes over. */
        for (int i = 0; i + 1 < count; i++)
            putf(&h, i ? ", %d" : "%d", (int)m_round(256*full / m_sqrt(sizes[i]*sizes[i+1])));
        puts_(&h, " };\n");
    }
    putf(&h, "enum { JUMP_FIRST = %d, JUMP_LAST = %d };\n", jump_min, jump_max);
    puts_(&h, "static const unsigned char scene_jump_turns[] = { ");
    for (int i = 0; i < lookup.n; i++) putf(&h, i ? ", %d" : "%d", lookup.v[i]);
    puts_(&h, " };\n");
    for (int k = 0; k < 2; k++) {
        Ints *values = k ? &glow : &dusk;
        putf(&h, "static const unsigned short %s[][16] = {\n", k ? "scene_glow" : "scene_dusk");
        for (int i = 0; i < values->n; i += 16) {
            puts_(&h, i ? ",\n    { " : "    { ");
            for (int j = 0; j < 16; j++) putf(&h, j ? ", %d" : "%d", color_555(values->v[i+j]));
            puts_(&h, " }");
        }
        puts_(&h, "\n};\n");
    }
    out("build/scenes.bin", &archive);
    out("build/scenes.h", &h);
}
