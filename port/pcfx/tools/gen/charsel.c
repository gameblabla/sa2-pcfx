/* The character selection screen's sprites for VDC1. */
#include "sheet.h"

static const int CORE_ANIMS[] = { 736, 737, 738, 739, 741, 742, 747 };
static const int BANNER_ANIMS[] = { 740, 743, 744, 745, 746, 748 }; /* JP, EN, DE, FR, ES, IT */

void gen_charsel(void) {
    Objects o = objects_load();
    Map palettes = {0};
    Sheet *s = alloc(o.n * sizeof *s);
    /* Hardware 32x32/32x16 keeps Sonic's full screen well under VDC1's
     * 64-sprite limit. */
    int n = sheets_of(&o, CORE_ANIMS, 7, &palettes, s);
    for (int i = 0; i < n; i++) {
        int a = s[i].anim;
        cut(&s[i], o.archive + s[i].first + 32, a >= 736 && a <= 739, (a >= 736 && a <= 739) || a == 741 || a == 747);
    }
    Patterns t = {0};
    arrange(&t, s, n);
    check(t.n + 20 <= 1020);
    /* All 6 localized SELECT A CHARACTER banners stream into [banner_slot,
     * banner_slot+20). Each row of 9 tiles is padded to 10 (even) so CGX 32x16
     * pairs stay 2-tile aligned on HuC6270. */
    if (t.n % 2) { static const u8 blank[128]; add_pattern(&t, blank); }
    int core_count = t.n, banner_slot = t.n;
    check(banner_slot + 20 <= 1020);
    Buf frames = {0}, pieces = {0}, banners = {0};
    int nframes = 0, npieces = 0;
    for (int i = 0; i < n; i++) {
        int first = npieces;
        for (int k = 0; k < s[i].count; k++) {
            const Item *it = &s[i].items[k];
            piece(&pieces, slot(&t, it), it->x, it->y, it->kind), npieces++;
        }
        frame(&frames, s[i].key, s[i].anim, s[i].w, s[i].h, first, npieces - first, s[i].pal), nframes++;
    }
    for (int b = 0; b < 6; b++) {
        const Record *r = 0;
        int found = 0;
        for (int i = 0; i < o.n; i++)
            if (o.r[i].anim == BANNER_ANIMS[b]) r = &o.r[i], found++;
        check(found == 1);
        int pal = map_add(&palettes, o.archive + r->off, 32, 0), cw = (r->w + 15) / 16, ch = (r->h + 15) / 16;
        check(r->size / 128 == 18 && cw == 9 && ch == 2);
        const u8 *raw = o.archive + r->off + 32;
        put(&banners, raw, 9*128), zeros(&banners, 128), put(&banners, raw + 9*128, r->size - 9*128), zeros(&banners, 128);
        int first = npieces;
        for (int row = 0; row < ch; row++)
            for (int c = 0; c < cw;) {
                int at = banner_slot + row*10 + c, wide = c + 1 < cw;
                if (wide) check(at % 2 == 0);
                piece(&pieces, at, c*16, row*16, wide), npieces++;
                c += wide ? 2 : 1;
            }
        frame(&frames, r->key, r->anim, r->w, r->h, first, npieces - first, pal), nframes++;
    }
    check(palettes.n <= 15);
    Buf blob = {0};
    for (int i = 0; i < palettes.n; i++) put(&blob, palettes.e[i].key, 32);
    zeros(&blob, 15*32 - blob.n);
    put16(&blob, 0x0088);
    for (int i = 0; i < 15; i++) put16(&blob, 0x1088); /* silhouette */
    check(blob.n == 512);
    Buf desc = {0};
    put32(&desc, nframes), put32(&desc, npieces), put32(&desc, core_count*128), put32(&desc, banner_slot);
    put(&desc, frames.p, frames.n);
    put(&desc, pieces.p, pieces.n);
    align(&desc, 4);
    check(desc.n <= 16384);
    int banner_off = 512 + desc.n + t.pats.n;
    put(&blob, desc.p, desc.n);
    put(&blob, t.pats.p, t.pats.n);
    put(&blob, banners.p, banners.n);
    align(&blob, 2048);
    Buf h = {0};
    putf(&h, "#define CHARSEL_BYTES %d\n#define CHARSEL_FRAME_COUNT %d\n#define CHARSEL_DESC_OFFSET 512\n", (int)blob.n, nframes);
    putf(&h, "#define CHARSEL_DESC_BYTES %d\n#define CHARSEL_PAT_OFFSET %d\n#define CHARSEL_PAT_BYTES %d\n",
         (int)desc.n, (int)(512 + desc.n), (int)t.pats.n);
    putf(&h, "#define CHARSEL_BANNER_OFFSET %d\n#define CHARSEL_BANNER_SLOT %d\n#define CHARSEL_BANNER_STRIDE %d\n",
         banner_off, banner_slot, 20*128);
    out("build/charsel.bin", &blob);
    out("build/charsel.h", &h);
    say("charsel: %d frames, %d pieces, %d+20=%d VDC1 patterns", nframes, npieces, core_count, core_count + 20);
}
