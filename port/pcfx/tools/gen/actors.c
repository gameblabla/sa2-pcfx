/* Pack the active entity and boss frames for the second VDC. */
#include "gen.h"

/* Same order as gSpriteInits_Enemies, including each enemy's projectiles. */
static const int ENEMIES[][5] = {
    {478}, {479,480,481}, {482}, {483,484}, {485,486,487}, {488,489,490,491}, {494}, {493}, {497,498}, {495,496},
    {492}, {503}, {504}, {499}, {514}, {513}, {500}, {512}, {501,502}, {507,508}, {509,510}, {511}, {505,506} };
static const int ZONES[][2] = { {547,561}, {561,570}, {570,581}, {581,584}, {584,595}, {595,612}, {612,619} };
static const int BOSSES[] = { 628,641,649,661,669,687,694,701,708,724 };
/* Captured characters and rescued cutscene sprites per boss index, then what a
 * boss borrows from another's numbers: the pilot hit by the player (629), the
 * Egg Bomber Tank's blasts (638, 639) and TA53's projectile and ring. */
static const int BOSS_EXTRAS[9][7] = {
    {129, 130, 135, 466, 467, 468}, /* Cream + Cheese */
    {629, 638, 639}, {222, 223, 629}, /* Tails */ {629}, {315, 316}, /* Knuckles */
    {0}, {0}, {0}, {475, 476, 791, 689, 1127}, /* Super Sonic and the TA53 capsule */
};
/* Stage intro letters, logo, wheel, icons and names, then the countdown. */
static int resident_ui(int a) { return a == 1112 || (a >= 1114 && a <= 1118) || a == 1129; }

#define ANIMS 2048
static void select_range(u8 *s, int lo, int hi) { for (int i = lo; i < hi; i++) s[i] = 1; }

static void animations(u8 *s, int index, const char *name) {
    if (index >= 21 || index % 3 == 2) {
        int boss = index < 21 ? index / 3 : index - 14;
        select_range(s, BOSSES[boss], BOSSES[boss+1]);
        if (boss < 9)
            for (int i = 0; i < 7 && BOSS_EXTRAS[boss][i]; i++) s[BOSS_EXTRAS[boss][i]] = 1;
        s[619] = 1;
        return;
    }
    select_range(s, ZONES[index/3][0], ZONES[index/3][1]);
    select_range(s, 530, 547);
    s[477] = s[613] = s[619] = s[724] = s[725] = s[727] = 1;
    const char *act = skip_past(name, "_act_");
    char *zone = alloc(act - name);
    memcpy(zone, name, act - name - 5);
    Data d = fs_read(fmt("../../data/sa2/maps/%s/act_%s/entities/enemies.bin", zone, act));
    int w = get32(d.p + 4), h = get32(d.p + 8);
    for (int c = 0; c < w*h; c++) {
        u32 offset = get32(d.p + 12 + 4*c);
        if (!offset) continue;
        for (u32 i = offset + 4; d.p[i] != 255; i += 7) {
            check(d.p[i+2] < 23);
            for (int k = 0; k < 5 && ENEMIES[d.p[i+2]][k]; k++) s[ENEMIES[d.p[i+2]][k]] = 1;
        }
    }
}

static int pattern_id(Map *patterns, const u8 *piece) {
    int i = map_find(patterns, piece, 128);
    if (i >= 0) return i;
    /* Reverse each plane's 16-bit rows. SATB bit 11 restores orientation. */
    u8 mirror[128];
    for (int k = 0; k < 128; k++) {
        int v = piece[k ^ 1], r = 0;
        for (int b = 0; b < 8; b++) r |= (v >> b & 1) << (7 - b);
        mirror[k] = r;
    }
    if ((i = map_find(patterns, mirror, 128)) >= 0) return i | 0x800;
    return map_add(patterns, piece, 128, 0);
}

static int larger_block(i32 a, i32 b, void *ctx) { return ((Map *)ctx)->e[b].len - ((Map *)ctx)->e[a].len; }

/* Prefer multi-cell packing for bosses and large countdown/UI sprites. */
static int allow_multicell(int anim, int w, int h) {
    return (anim >= 628 && anim < 724) || anim == 1130 || anim == 223 || anim == 316 || anim == 791 || (w >= 32 && h >= 32);
}
static int selected_anim(const u8 *s, int anim) { return anim < 0 ? s[ANIMS-1] : s[anim]; }

BankSizes make_bank(const u8 *selected, const Sprite *records, int n, const u8 *art, int blocks, Buf *o) {
    Map palettes = {0}, patterns = {0};
    /* Reserve aligned, contiguous VDC patterns for multi-cell HuC6270 sprites
     * (bosses, START banner, etc.). These stay strictly below FIXED_OBJECTS. */
    Map block_ids = {0};
    Ints raw = {0}; /* is_block, id or pattern, x, y, shape code */
    Buf frames = {0};
    int used = 0, nframes = 0;
    const Piece *p;
    /* The stage intro shows its wheel, icons and zone name at once, more than
     * the overflow cache holds. Number that art first so it stays resident. */
    for (int i = 0; i < n; i++) {
        const Sprite *r = &records[i];
        if (resident_ui(r->anim) && selected_anim(selected, r->anim) && !allow_multicell(r->anim, r->w, r->h)) {
            int np = tile_frame(art + r->off + 32, r->w, r->h, 0, &p);
            for (int k = 0; k < np; k++) pattern_id(&patterns, p[k].cells);
        }
    }
    for (int i = 0; i < n; i++) {
        const Sprite *r = &records[i];
        if (!selected_anim(selected, r->anim)) continue;
        int pal = map_add(&palettes, art + r->off, 32, 0), start = raw.n / 5;
        /* Only pack non-16x16 shapes when it keeps resident blocks well under
         * 840. Reserve extra headroom for boss banks so everything pins cleanly. */
        int budget = r->anim >= 628 && r->anim < 724 ? 808 : blocks;
        int np = tile_frame(art + r->off + 32, r->w, r->h, allow_multicell(r->anim, r->w, r->h), &p);
        for (int k = 0; k < np; k++) {
            int code = p[k].flag, count = p[k].ncells, x = p[k].x, y = p[k].y;
            const u8 *block = p[k].cells;
            if (code && (map_find(&block_ids, block, 128*count) >= 0 || used + count <= budget)) {
                int id = map_find(&block_ids, block, 128*count);
                if (id < 0) id = map_add(&block_ids, block, 128*count, 0), used += count;
                push(&raw, 1), push(&raw, id), push(&raw, x), push(&raw, y), push(&raw, code);
                continue;
            }
            for (int c = 0; c < count; c++) {
                const u8 *piece = block + 128*c;
                int any = 0;
                for (int b = 0; b < 128; b++) any |= piece[b];
                if (any) {
                    push(&raw, 0), push(&raw, pattern_id(&patterns, piece));
                    push(&raw, x + c%2*16), push(&raw, y + c/2*16), push(&raw, 0);
                }
            }
        }
        put32(&frames, r->key), put16(&frames, start), put8(&frames, raw.n/5 - start);
        put8(&frames, pal), put8(&frames, r->w), put8(&frames, r->h), put16(&frames, 0);
        nframes++;
    }
    /* Emit resident blocks sorted largest-first (8, 4, 2) for ZERO wasted
     * alignment padding! */
    Buf resident = {0};
    i32 *items = alloc(block_ids.n * sizeof *items), *pat = alloc(block_ids.n * sizeof *pat);
    for (int i = 0; i < block_ids.n; i++) items[i] = i;
    sort(items, block_ids.n, larger_block, &block_ids);
    for (int i = 0; i < block_ids.n; i++) {
        const Entry *e = &block_ids.e[items[i]];
        align(&resident, e->len);
        pat[items[i]] = resident.n / 128;
        put(&resident, e->key, e->len);
    }
    int base = resident.n / 128;
    check(base <= 840);
    Buf pieces = {0};
    for (int i = 0; i < raw.n; i += 5) {
        put16(&pieces, raw.v[i] ? pat[raw.v[i+1]] | raw.v[i+4] : raw.v[i+1] + base);
        put8(&pieces, raw.v[i+2]), put8(&pieces, raw.v[i+3]);
    }
    int count = base + patterns.n;
    Buf bank = {0};
    put32(&bank, nframes), put32(&bank, raw.n/5), put32(&bank, palettes.n), put32(&bank, count);
    put(&bank, frames.p, frames.n);
    put(&bank, pieces.p, pieces.n);
    for (int i = 0; i < palettes.n; i++) put(&bank, palettes.e[i].key, 32);
    BankSizes sizes = { bank.n, palettes.n, count, raw.n/5 };
    put(&bank, resident.p, resident.n);
    for (int i = 0; i < patterns.n; i++) put(&bank, patterns.e[i].key, 128);
    align(&bank, 2048);
    put(o, bank.p, bank.n);
    return sizes;
}

void gen_actors(void) {
    Objects o = objects_load();
    const char *h = (const char *)fs_read("build/acts.h").p;
    const char *names[24];
    int nnames = 0;
    while ((h = find(h, "/* zone_"))) {
        h += 3;
        const char *end = skip_past(h, " */") - 3;
        char *s = alloc(end - h + 1);
        memcpy(s, h, end - h);
        check(nnames < 24);
        names[nnames++] = s;
    }
    check(nnames == 24);
    Buf banks = {0}, header = {0};
    /* SA2_ANIM_STAGE has one frame per variant in manifest order. */
    Ints labels = {0}, icons = {0}, zone_names = {0};
    for (int i = 0; i < o.n; i++) {
        if (o.r[i].anim == 1123) push(&labels, o.r[i].key);
        if (o.r[i].anim == 1116) push(&icons, o.r[i].key); /* Per-zone Stage Intro icons */
        if (o.r[i].anim == 1117) push(&zone_names, o.r[i].key);
    }
    check(labels.n == 11);
    const char *shared[7];
    Sprite *active = alloc(o.n * sizeof *active);
    puts_(&header, "static const struct { unsigned sector, bytes; } actors[] = {\n");
    for (int index = 0; index < 23; index++) {
        const char *name = names[index];
        /* Act 1 and Act 2 of each zone share one actors.bin bank so switching
         * Act 1 -> Act 2 skips the CD read and VRAM/KRAM re-upload entirely. */
        if (index < 21 && index % 3 == 1) {
            puts_(&header, shared[index / 3]);
            continue;
        }
        int zone = index >= 21 ? index - 14 : index / 3, label0, label1;
        u8 *s = alloc(ANIMS);
        if (index < 21 && index % 3 == 0) {
            animations(s, index, name);
            animations(s, index + 1, names[index + 1]);
            label0 = labels.v[0], label1 = labels.v[1];
            s[1129] = s[1130] = 1; /* 3, 2, 1 countdown and START */
            s[735] = s[881] = 1;   /* Two-player lap bonus and confusion */
            if (index == 0) { /* The title demo plays here: DEMO PLAY and PRESS START. */
                s[1044] = 1;
                select_range(s, 1106, 1112);
            }
        } else {
            animations(s, index, name);
            label0 = label1 = labels.v[index >= 21 ? index - 19 : 4 + index / 3];
        }
        select_range(s, 1120, 1125);
        select_range(s, 846, 855);
        s[477] = s[730] = s[871] = s[872] = s[873] = 1;
        if (index == 22) { /* Super Sonic flies here with no dust, shields or special rings. */
            for (int i = 846; i < 855; i++) s[i] = 0;
            s[730] = s[872] = s[873] = 0;
        }
        /* Game Over (731), Pause Menu (1066..1071), and Stage Intro UI (1112..1118). */
        s[731] = 1;
        select_range(s, 1066, 1072);
        select_range(s, 1112, 1119);
        int icon = icons.v[zone];
        /* XX has one name frame, then True Area 53 and BOSS ATTACK! have four each. */
        check(zone_names.n == 37);
        int first = index < 21 && index % 3 == 2 ? 33 : index == 22 ? 29 : zone * 4;
        int last = imin(zone_names.n, first + (index == 21 ? 1 : 4)), n = 0;
        for (int i = 0; i < o.n; i++) {
            const Record *r = &o.r[i];
            if (r->anim == 1123 && r->key != (u32)label0 && r->key != (u32)label1) continue;
            if (r->anim == 1116 && r->key != (u32)icon) continue;
            if (r->anim == 1117) {
                int found = 0;
                for (int k = first; k < last; k++) found |= (u32)zone_names.v[k] == r->key;
                if (!found) continue;
            }
            active[n++] = (Sprite){ r->key, r->off, r->size, r->anim, r->w, r->h };
        }
        Buf bank = {0};
        BankSizes z = make_bank(s, active, n, o.archive, 256, &bank);
        check(z.desc <= 15360 && z.palettes <= 32 && z.patterns <= 1728);
        const char *entry = fmt("    { %u, %u },\n", (unsigned)(banks.n / 2048), (unsigned)bank.n);
        puts_(&header, entry);
        if (index < 21 && index % 3 == 0) shared[zone] = entry;
        put(&banks, bank.p, bank.n);
        say("%s: %u KiB desc=%d pals=%d pats=%d pieces=%d", name, (unsigned)(bank.n / 1024), z.desc, z.palettes, z.patterns, z.pieces);
    }
    puts_(&header, "};\nstatic const unsigned short boss_hit_palettes[9][16] = {\n");
    for (int i = 1; i < 10; i++) {
        u16 c[16];
        pal_colors(fmt("../../graphics/sa2/boss_%d_hit.pal", i), 0, 16, c);
        puts_(&header, "    { ");
        for (int k = 0; k < 16; k++) putf(&header, k ? ", %d" : "%d", c[k]);
        puts_(&header, " },\n");
    }
    puts_(&header, "};\n");
    /* The pause menu's cursor swaps the colors of CONTINUE and QUIT, which
     * Task_PauseMenuUpdate does in the GBA's palette memory. */
    const Record *first = 0, *last = 0;
    for (int i = 0; i < o.n; i++)
        if (o.r[i].anim >= 1066 && o.r[i].anim <= 1071) {
            if (!first) first = &o.r[i];
            last = &o.r[i];
            check(!memcmp(o.archive + first->off, o.archive + o.r[i].off, 32));
        }
    static const int swap[16] = { 0,1,2,3,4,5,6,7,8,12,13,14,9,10,11,15 };
    putf(&header, "enum { PAUSE_FIRST = %u, PAUSE_LAST = %u };\nstatic const unsigned short pause_quit_palette[16] = { ",
         first->key, last->key);
    for (int k = 0; k < 16; k++) putf(&header, k ? ", %d" : "%d", get16(o.archive + first->off + 2*swap[k]));
    puts_(&header, " };\n");
    out("build/actors.bin", &banks);
    out("build/actors.h", &header);
    say("Total actors.bin: %u KiB (%u bytes)", (unsigned)(banks.n / 1024), (unsigned)banks.n);
}
