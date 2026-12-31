/* The title and opening intro UI/sprite variants in native SATB pattern order. */
#include "gen.h"

/* The port's credit joins the copyright notice, above "Licensed by Nintendo"
 * and drawn as that is: dark strokes, a white rim and a soft edge. */
#define CREDIT "PC-FX port by gameblabla"
#define CREDIT_RIGHT 232
#define CREDIT_ROWS 8
static const struct { char c; const char *rows; } GLYPHS[] = {
    {'P', "####. #...# #...# ####. #.... #.... #.... ..... ....."},
    {'C', ".###. #...# #.... #.... #.... #...# .###. ..... ....."},
    {'F', "##### #.... #.... ####. #.... #.... #.... ..... ....."},
    {'X', "#...# #...# .#.#. ..#.. .#.#. #...# #...# ..... ....."},
    {'-', "... ... ... ### ... ... ... ... ..."},
    {'p', "..... ..... ####. #...# #...# #...# ####. #.... #...."},
    {'o', "..... ..... .###. #...# #...# #...# .###. ..... ....."},
    {'r', ".... .... #.## ##.. #... #... #... .... ...."},
    {'t', ".#. .#. ### .#. .#. .#. .## ... ..."},
    {'b', "#.... #.... ####. #...# #...# #...# ####. ..... ....."},
    {'y', "..... ..... #...# #...# #...# .#.#. ..#.. ..#.. .#..."},
    {'g', "..... ..... .#### #...# #...# #...# .#### ....# .###."},
    {'a', ".... .... ###. ...# .### #..# .### .... ...."},
    {'m', "..... ..... ####. #.#.# #.#.# #.#.# #.#.# ..... ....."},
    {'e', "..... ..... .###. #...# ##### #.... .###. ..... ....."},
    {'l', "# # # # # # # . ."},
    {' ', ".. .. .. .. .. .. .. .. .."},
};

/* CREDIT_ROWS more rows on top, the last strokes just above the notice. */
static u8 *add_credit(const u8 *pixels, int width, int height) {
    static int ink[1024][2];
    int n = 0, x = 0;
    for (const char *c = CREDIT; *c; c++) {
        const char *s = 0;
        for (unsigned i = 0; i < sizeof GLYPHS / sizeof *GLYPHS; i++)
            if (GLYPHS[i].c == *c) s = GLYPHS[i].rows;
        check(s);
        int w = 0;
        while (s[w] && s[w] != ' ') w++;
        for (int row = 0, i = 0; s[i]; i++) {
            if (s[i] == ' ') { row++; continue; }
            if (s[i] == '#') check(n < 1024), ink[n][0] = x + i - row*(w+1), ink[n][1] = row, n++;
        }
        x += w + 1;
    }
    int left = CREDIT_RIGHT - x, top = CREDIT_ROWS - 1;
    u8 *o = alloc((size_t)width * (height + CREDIT_ROWS));
    memcpy(o + CREDIT_ROWS*width, pixels, (size_t)width * height);
    /* Palette: 1 black, 2 white, 13 light grey. A grid with a margin of 2. */
    static u8 is_ink[13][256], near[13][256], edge[13][256];
    for (int i = 0; i < n; i++) is_ink[ink[i][1]+2][ink[i][0]+2] = 1;
    for (int y = 0; y < 13; y++)
        for (int i = 0; i < 256; i++)
            if (is_ink[y][i])
                for (int b = -1; b <= 1; b++)
                    for (int a = -1; a <= 1; a++) near[y+b][i+a] = 1;
    for (int y = 0; y < 13; y++)
        for (int i = 0; i < 256; i++)
            if (near[y][i]) edge[y][i-1] = edge[y][i+1] = edge[y-1][i] = edge[y+1][i] = 1;
    u8 (*layers[3])[256] = { edge, near, is_ink };
    static const int colors[3] = { 13, 2, 1 };
    for (int l = 0; l < 3; l++)
        for (int y = 0; y < 13; y++)
            for (int i = 0; i < 256; i++) {
                if (!layers[l][y][i]) continue;
                int at = (top + y - 2) * width + left + i - 2;
                if (colors[l] != 13 || !o[at]) o[at] = colors[l];
            }
    return o;
}

static Buf patterns, pieces, frames;
static Map pat_map, palettes;
static int npieces;

static void add_frame(int anim, int variant, int width, int height, const u8 *palette, const u8 *pix, int w, int h, int most) {
    int pal = map_add(&palettes, palette, 32, 0), first = npieces;
    Cell *cells;
    int n = encode_vdc_pieces(pix, w, h, 0, &cells);
    check(n <= most);
    for (int i = 0; i < n; i++) {
        int id = map_find(&pat_map, cells[i].data, 128);
        if (id < 0) id = map_add(&pat_map, cells[i].data, 128, 0), put(&patterns, cells[i].data, 128);
        put16(&pieces, id), put8(&pieces, cells[i].x), put8(&pieces, cells[i].y), npieces++;
    }
    putf(&frames, "    { %d, %d, %d, %d, %d, %d, %d },\n", anim, variant, width, height, first, npieces - first, pal);
}

void gen_title(void) {
    Objects o = objects_load();
    static const int anims[] = { 830, 831, 832, 868, 874, 875, 876, 877, 878 };
    static const int flares[][2] = { {20}, {36}, {52}, {68}, {92}, {124}, {148, 180} };
    for (int a = 0; a < 9; a++) {
        int anim = anims[a], variant = 0;
        for (int i = 0; i < o.n; i++) {
            const Record *r = &o.r[i];
            if (r->anim != anim) continue;
            const u8 *palette = o.archive + r->off;
            int width = r->w, height = r->h, pw = (width + 15) / 16 * 16;
            u8 *cells = cell_pixels(palette + 32, width, height), *pix = alloc((size_t)width * height);
            for (int y = 0; y < height; y++) memcpy(pix + y*width, cells + y*pw, width);
            if (anim == 830) pix = add_credit(pix, width, height), height += CREDIT_ROWS;
            if (anim == 832) {
                /* CreateLensFlareAnimation uses the final graphic twice, at two
                 * different scales. Preserve the pivot at the center. */
                check(variant < 7);
                const int *xs = flares[variant];
                for (int k = 0; k < 2 && xs[k]; k++) {
                    int scale = 2*xs[k] + 176, w = width*scale/256, h = height*scale/256;
                    u8 *scaled = alloc((size_t)w * h);
                    for (int y = 0; y < h; y++)
                        for (int x = 0; x < w; x++) scaled[y*w + x] = pix[(y*height/h)*width + x*width/w];
                    add_frame(anim, variant, w, h, palette, scaled, w, h, 4096);
                    variant++;
                }
            } else {
                add_frame(anim, variant, width, height, palette, pix, width, height, 4096);
                variant++;
            }
        }
    }
    /* KING composites its planes before Tetsu. Put the two fading credits on
     * VDC so Tetsu can blend them against the live wave pixels. */
    Data screens = fs_read("build/screens.bin");
    for (int screen = 96; screen <= 97; screen++) {
        const u8 *d = screens.p + screen_sector(screen) * 2048;
        check(get32(d) == 30 && get32(d+4) == 20 && get32(d+8) == 4);
        const u8 *bat = d + 544, *words = d + 1744;
        int bank = get16(bat) >> 12;
        for (int i = 0; i < 600; i++) check(get16(bat + 2*i) >> 12 == bank);
        u8 *pix = alloc(240 * 160);
        for (int y = 0; y < 160; y++)
            for (int x = 0; x < 240; x++)
                pix[y*240 + x] = get16(words + 2*((get16(bat + 2*(y/8*30 + x/8)) & 4095)*16 + y%8*2 + x%8/4)) >> (12 - x%4*4) & 15;
        add_frame(screen, 0, 240, 160, d + 32 + bank*32, pix, 240, 160, 64);
    }
    check(patterns.n <= 1020*128 && palettes.n <= 8);
    Buf blob = {0};
    for (int i = 0; i < palettes.n; i++) put(&blob, palettes.e[i].key, 32);
    size_t colors = blob.n;
    zeros(&blob, 256 - blob.n);
    /* Dim unselected labels using Tetsu's high luminance byte. */
    for (size_t i = 0; i < colors; i += 2) {
        int v = get16(blob.p + i);
        put16(&blob, (v & 255) | (v >> 9) << 8);
    }
    zeros(&blob, 512 - blob.n);
    put(&blob, pieces.p, pieces.n);
    align(&blob, 4);
    int pat_offset = blob.n;
    put(&blob, patterns.p, patterns.n);
    align(&blob, 2048);
    Buf h = {0};
    putf(&h, "#define TITLE_BYTES %d\n#define TITLE_PIECE_OFFSET 512\n#define TITLE_PAT_OFFSET %d\n#define TITLE_PAT_BYTES %d\n"
         "static const struct { u16 anim, variant, w, h, first, count, pal; } labels[] = {\n",
         (int)blob.n, pat_offset, (int)patterns.n);
    put(&h, frames.p, frames.n);
    puts_(&h, "};\n");
    waves(&blob);
    out("build/title.bin", &blob);
    out("build/title.h", &h);
}
