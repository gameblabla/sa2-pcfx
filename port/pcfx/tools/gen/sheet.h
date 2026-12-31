/* A menu sprite frame cut into 32x32, 32x16 and 16x16 hardware sprites. */
#include "gen.h"

typedef struct { int kind, x, y; const u8 *cell[4]; } Item; /* kind: 0, 1 or 3 */
typedef struct { int anim, key, w, h, pal, first, count; Item *items; } Sheet;

static int solid(const u8 *p) {
    for (int i = 0; i < 128; i++)
        if (p[i]) return 1;
    return 0;
}

/* image holds cw by ch cells; quads and pairs say which shapes to try. */
static void cut(Sheet *s, const u8 *image, int quads, int pairs) {
    int cw = (s->w + 15) / 16, ch = (s->h + 15) / 16, n = 0;
    u8 *used = alloc(cw * ch);
    s->items = alloc((size_t)cw * ch * sizeof *s->items);
#define CELL(r, c) (image + ((r)*cw + (c))*128)
    if (quads)
        for (int r = 0; r < ch - 1; r++)
            for (int c = 0; c < cw - 1; c++) {
                if (used[r*cw+c] || used[r*cw+c+1] || used[(r+1)*cw+c] || used[(r+1)*cw+c+1]) continue;
                Item it = { 3, c*16, r*16, { CELL(r,c), CELL(r,c+1), CELL(r+1,c), CELL(r+1,c+1) } };
                if (solid(it.cell[0]) + solid(it.cell[1]) + solid(it.cell[2]) + solid(it.cell[3]) < 4) continue;
                s->items[n++] = it;
                used[r*cw+c] = used[r*cw+c+1] = used[(r+1)*cw+c] = used[(r+1)*cw+c+1] = 1;
            }
    if (pairs)
        for (int r = 0; r < ch; r++)
            for (int c = 0; c < cw - 1; c++) {
                if (used[r*cw+c] || used[r*cw+c+1]) continue;
                if (!solid(CELL(r,c)) || !solid(CELL(r,c+1))) continue;
                s->items[n++] = (Item){ 1, c*16, r*16, { CELL(r,c), CELL(r,c+1) } };
                used[r*cw+c] = used[r*cw+c+1] = 1;
            }
    for (int r = 0; r < ch; r++)
        for (int c = 0; c < cw; c++)
            if (!used[r*cw+c] && solid(CELL(r,c))) s->items[n++] = (Item){ 0, c*16, r*16, { CELL(r,c) } };
#undef CELL
    s->count = n;
}

typedef struct { Map q, p, s; Buf pats; int n; } Patterns;

static void add_pattern(Patterns *t, const u8 *tile) { put(&t->pats, tile, 128), t->n++; }
static int item_key(const Item *it, u8 *key) {
    int n = it->kind == 3 ? 4 : it->kind == 1 ? 2 : 1;
    for (int i = 0; i < n; i++) memcpy(key + 128*i, it->cell[i], 128);
    return n * 128;
}
/* Emit quads (aligned to 4), pairs (aligned to 2), then dedup singles into any
 * matching slot. */
static void arrange(Patterns *t, Sheet *sheets, int nsheets) {
    static const u8 blank[128];
    for (int pass = 0; pass < 3; pass++) {
        int kind = pass == 0 ? 3 : pass == 1 ? 1 : 0;
        Map *map = pass == 0 ? &t->q : pass == 1 ? &t->p : &t->s;
        for (int s = 0; s < nsheets; s++)
            for (int i = 0; i < sheets[s].count; i++) {
                const Item *it = &sheets[s].items[i];
                if (it->kind != kind) continue;
                u8 key[512];
                int len = item_key(it, key), cells = len / 128;
                if (map_find(map, key, len) >= 0) continue;
                while (t->n % cells) add_pattern(t, blank);
                map_add(map, key, len, t->n);
                if (kind == 0) { add_pattern(t, it->cell[0]); continue; }
                for (int c = 0; c < cells; c++) {
                    if (solid(it->cell[c])) map_add(&t->s, it->cell[c], 128, t->n);
                    add_pattern(t, it->cell[c]);
                }
            }
    }
}
static int slot(const Patterns *t, const Item *it) {
    const Map *map = it->kind == 3 ? &t->q : it->kind == 1 ? &t->p : &t->s;
    u8 key[512];
    int len = item_key(it, key), i = map_find(map, key, len);
    check(i >= 0);
    return map->e[i].value;
}
static void piece(Buf *b, int pat, int x, int y, int cg) { put16(b, pat), put8(b, x), put8(b, y), put8(b, cg), put8(b, 0); }
static inline void frame(Buf *b, u32 key, int anim, int w, int h, int first, int count, int pal) {
    put32(b, key), put16(b, anim), put16(b, w), put16(b, h), put16(b, first), put16(b, count), put8(b, pal), put8(b, 0);
}
/* The frames of the listed animations, each with its palette number. */
static inline int sheets_of(const Objects *o, const int *anims, int nanims, Map *palettes, Sheet *s) {
    int n = 0;
    for (int a = 0; a < nanims; a++)
        for (int i = 0; i < o->n; i++) {
            const Record *r = &o->r[i];
            if (r->anim != anims[a]) continue;
            s[n++] = (Sheet){ r->anim, r->key, r->w, r->h, map_add(palettes, o->archive + r->off, 32, 0), r->off, 0, 0 };
        }
    return n;
}
