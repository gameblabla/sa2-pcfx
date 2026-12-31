/* Course Selection Screen sprites (anims 749..764) for VDC1. */
#include "sheet.h"

void gen_coursesel(void) {
    Objects o = objects_load();
    Map palettes = {0};
    Sheet *s = alloc(o.n * sizeof *s);
    int anims[16];
    for (int i = 0; i < 16; i++) anims[i] = 749 + i;
    int n = sheets_of(&o, anims, 16, &palettes, s);
    /* Merge 32x16 pairs on wide labels/paths to stay well under 64 SATB entries. */
    for (int i = 0; i < n; i++) {
        int a = s[i].anim, wide = (a >= 755 && a <= 757) || a >= 761;
        cut(&s[i], o.archive + s[i].first + 32, wide, wide);
    }
    Patterns t = {0};
    arrange(&t, s, n);
    check(t.n <= 1020 && palettes.n <= 16);
    Buf frames = {0}, pieces = {0};
    int npieces = 0, title_bank = -1;
    u8 titles[64] = {0}, others[64] = {0};
    for (int i = 0; i < n; i++) {
        int first = npieces;
        for (int k = 0; k < s[i].count; k++) {
            const Item *it = &s[i].items[k];
            piece(&pieces, slot(&t, it), it->x, it->y, it->kind), npieces++;
        }
        frame(&frames, s[i].key, s[i].anim, s[i].w, s[i].h, first, npieces - first, s[i].pal);
        /* The title takes the character's color. */
        if (s[i].anim >= 763) {
            check(title_bank < 0 || title_bank == s[i].pal);
            title_bank = s[i].pal, titles[s[i].pal] = 1;
        } else others[s[i].pal] = 1;
    }
    check(title_bank >= 0 && !(titles[title_bank] && others[title_bank]));
    Buf blob = {0};
    for (int i = 0; i < palettes.n; i++) put(&blob, palettes.e[i].key, 32);
    zeros(&blob, 512 - blob.n);
    for (int number = 182; number < 187; number++) {
        u16 c[16];
        pal_colors(fmt("../../graphics/sa2/obj_palettes/pal_%d.pal", number), 0, 16, c);
        for (int i = 0; i < 16; i++) put16(&blob, c[i]);
    }
    int pal_bytes = blob.n;
    Buf desc = {0};
    put32(&desc, n), put32(&desc, npieces), put32(&desc, t.n*128), put32(&desc, 0);
    put(&desc, frames.p, frames.n);
    put(&desc, pieces.p, pieces.n);
    align(&desc, 4);
    check(desc.n <= 16384);
    put(&blob, desc.p, desc.n);
    put(&blob, t.pats.p, t.pats.n);
    align(&blob, 2048);
    Buf h = {0};
    putf(&h, "#define COURSESEL_BYTES %d\n#define COURSESEL_FRAME_COUNT %d\n#define COURSESEL_DESC_OFFSET %d\n#define COURSESEL_TITLE_BANK %d\n",
         (int)blob.n, n, pal_bytes, title_bank);
    putf(&h, "#define COURSESEL_DESC_BYTES %d\n#define COURSESEL_PAT_OFFSET %d\n#define COURSESEL_PAT_BYTES %d\n",
         (int)desc.n, (int)(pal_bytes + desc.n), (int)t.pats.n);
    out("build/coursesel.bin", &blob);
    out("build/coursesel.h", &h);
    say("coursesel: %d frames, %d pieces, %d VDC1 patterns, %d palettes", n, npieces, t.n, palettes.n);
}
