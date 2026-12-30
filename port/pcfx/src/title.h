#pragma once
#include "../build/title.h"
#ifndef BINARY_LBA_TITLE_BIN
#define BINARY_LBA_TITLE_BIN 0
#endif

extern void CreateTitleScreen(void);
extern void CreateTitleScreenAndSkipIntro(void);
extern unsigned PcfxTitleLogo(void);
extern void PcfxReadTitleRegs(unsigned *dispCnt, unsigned *bg1ScrollX, unsigned *bg1ScrollY,
                              unsigned *bldCnt, unsigned *bldAlpha, unsigned *bldY);

// Keep the previous SATs intact while the engine runs tasks and loads backgrounds.
static u16 title_sat[2][64][4];
static unsigned title_count[2];
static u8 title_lines[2][HEIGHT];

static void title_commit_sat(int chip)
{
    vdc_set_vram_write(chip, 0xff00);
    vdc_vram_stream(chip);
    for (unsigned i = 0; i < 64; i++)
        for (unsigned j = 0; j < 4; j++)
            vdc_vram_put(chip, i < title_count[chip] ? title_sat[chip][i][j] : 0);
    vdc_set_satb_address(chip, 0xff00);
    vdc_setreg(chip, VDC_REG_CR, VDC_CR_SB);
    vdc_setreg(chip, VDC_REG_DCR, VDC_DCR_SATB_AUTO);
}

static void title_piece(int x, int y, unsigned pattern, unsigned pal)
{
    int first = y < 0 ? 0 : y;
    int end = y + 16 > HEIGHT ? HEIGHT : y + 16;
    // Keep earlier OAM pieces on the front chip until a scanline fills.
    for (int chip = VDC1; chip >= VDC0; chip--) {
        if (title_count[chip] >= 64) continue;
        int line = first;
        while (line < end && title_lines[chip][line] < 16) line++;
        if (line != end) continue;
        for (line = first; line < end; line++) title_lines[chip][line]++;
        u16 *out = title_sat[chip][title_count[chip]++];
        out[0] = y + 64;
        out[1] = x + 32;
        out[2] = (pattern + (chip == VDC0 ? sizeof actor_tiles / 128 : 0)) * 2;
        out[3] = pal;
        return;
    }
}
static int start_game;
static int title_mode_logo8;
static int title_bg1_id = -1, title_bg3_id = -1;
static int title_bg_mode = -1;
static u16 title_base_pal[256];
static int title_last_fade = -1;
static u16 title_logo_target = 0x57d6; /* solid water blue fallback */
static const struct { u16 pat; u8 x, y; } *title_pieces;

static u16 blend_yuv(u16 a, u16 b, unsigned t)
{
    /* Blend YUV color a toward b with weight t in [0, 16]. */
    if (t == 0) return a;
    if (t >= 16) return b;
    unsigned it = 16u - t;
    unsigned y = (((a >> 8) & 255u) * it + ((b >> 8) & 255u) * t + 8u) >> 4;
    unsigned u = (((a >> 4) & 15u) * it + ((b >> 4) & 15u) * t + 8u) >> 4;
    unsigned v = ((a & 15u) * it + (b & 15u) * t + 8u) >> 4;
    return (u16)((y << 8) | (u << 4) | v);
}

static void title_apply_fade(unsigned bldCnt, unsigned bldAlpha, unsigned bldY)
{
    unsigned eff = (bldCnt >> 6) & 3u;
    int key;
    if (eff == 2u && (bldY & 31u)) {
        unsigned y = bldY & 31u;
        if (y > 16u) y = 16u;
        key = (int)(0x20000u | y);
    } else if (eff == 3u && (bldY & 31u)) {
        unsigned y = bldY & 31u;
        if (y > 16u) y = 16u;
        key = (int)(0x30000u | y);
    } else if (eff == 1u && (title_bg1_id == TM_INTRO_PRESENTED_BY_SEGA ||
                              title_bg1_id == TM_INTRO_CREATED_BY_SONIC_TEAM)) {
        unsigned eva = bldAlpha & 31u;
        if (eva > 16u) eva = 16u;
        key = (int)(0x10000u | eva);
    } else {
        key = 0;
    }
    if (key == title_last_fade) return;
    title_last_fade = key;

    if (key == 0) {
        for (int i = 0; i < 256; i++) tetsu_set_palette(i, title_base_pal[i]);
        return;
    }
    unsigned mode = (unsigned)key >> 16;
    unsigned amt = (unsigned)key & 31u;
    if (mode == 2u) {
        /* Lighten (white flash on lens flare transition). */
        for (int i = 0; i < 256; i++) tetsu_set_palette(i, blend_yuv(title_base_pal[i], 0xfd88u, amt));
    } else if (mode == 3u) {
        /* Darken. */
        for (int i = 0; i < 256; i++) tetsu_set_palette(i, blend_yuv(title_base_pal[i], 0x0288u, amt));
    } else if (mode == 1u) {
        /* Alpha-fade SEGA / Sonic Team logo against the water backdrop. */
        int base = (title_bg1_id == TM_INTRO_PRESENTED_BY_SEGA) ? 192 : 208;
        unsigned fade_out = 16u - amt;
        for (int i = base; i < base + 16; i++)
            tetsu_set_palette(i, blend_yuv(title_base_pal[i], title_logo_target, fade_out));
    }
}

/* Defined in charsel.h / coursesel.h (included right after title.h). */
static int charsel_active, coursesel_active, menu_active;
static void charsel_begin_frame(void);
static void charsel_end_frame(void);
static void coursesel_begin_frame(void);
static void coursesel_end_frame(void);
static void menus_begin_frame(void);
static void menus_end_frame(void);

void PcfxStartStory(void) { start_game = 1; }

static void draw_title_frame(unsigned anim, unsigned variant, int x, int y, unsigned pal_or_dim, int is_title_label)
{
    if (!title_pieces) return;
    for (unsigned i = 0; i < sizeof labels / sizeof *labels; i++) {
        const __typeof__(*labels) *f = labels + i;
        if (f->anim != anim || f->variant != variant) continue;
        if (anim == 830) {
            x = (WIDTH - f->w) / 2;
            y = HEIGHT - f->h - 4;
        } else if (anim == 831 || anim == 832) {
            x -= f->w / 2;
            y -= f->h / 2;
        } else {
            x -= f->w / 2;
            y -= f->h / 2;
        }
        int is_menu_item = (anim == 868 || (anim >= 874 && anim <= 878));
        unsigned pal = f->pal + (is_title_label && is_menu_item && variant && !pal_or_dim ? 8 : 0);
        for (unsigned j = 0; j < f->count; j++) {
            const __typeof__(*title_pieces) *p = title_pieces + f->first + j;
            int sx = x + p->x, sy = y + p->y;
            if (sx <= -16 || sx >= WIDTH || sy <= -16 || sy >= HEIGHT) continue;
            title_piece(sx, sy, p->pat, pal);
        }
        break;
    }
}

void PcfxTitleSprite(unsigned anim, unsigned variant, int x, int y, unsigned selected)
{
    draw_title_frame(anim, variant, x, y, selected, 1);
}

// Keep the two contiguous screen ranges in the idle act window. CD data
// reads stop CD-DA, so finish both before starting the title tasks.
static unsigned title_range_bytes(unsigned first, unsigned last)
{
    return (screens[last].sector - screens[first].sector) * 2048 + screens[last].bytes;
}

static int preload_title(void)
{
    unsigned text = title_range_bytes(TM_INTRO_PRESENTED_BY_SEGA, TM_INTRO_CREATED_BY_SONIC_TEAM);
    unsigned art = title_range_bytes(TM_TITLE_SCREEN_BG, TM_SA2_LOGO_EN);
    if (text > 0x54000 || art > 0x54000 - text) return 0;
    return load_bank(BINARY_LBA_SCREENS_BIN + screens[TM_INTRO_PRESENTED_BY_SEGA].sector,
                     level_start, level_start + text)
        && load_bank(BINARY_LBA_SCREENS_BIN + screens[TM_TITLE_SCREEN_BG].sector,
                     level_start + text, level_start + text + art);
}

static int title_load_screen(unsigned id, int slot_bg1, int is_logo)
{
    unsigned bytes = screens[id].bytes;
    unsigned first = id < TM_TITLE_SCREEN_BG ? TM_INTRO_PRESENTED_BY_SEGA : TM_TITLE_SCREEN_BG;
    unsigned base = first == TM_TITLE_SCREEN_BG
        ? title_range_bytes(TM_INTRO_PRESENTED_BY_SEGA, TM_INTRO_CREATED_BY_SONIC_TEAM) : 0;
    const u8 *data = level_start + base + (screens[id].sector - screens[first].sector) * 2048;
    if (bytes < 2048) return 0;
    unsigned w = read32(data), h = read32(data + 4);
    unsigned depth = read32(data + 8);
    unsigned size = read32(data + 12);
    if (!w || !h || w > 64 || h > 64 || (depth != 4 && depth != 8) || w * h * 2 > bytes - 544 || size > bytes - 544 - w * h * 2)
        return 0;
    const u16 *palette = (const u16 *)(data + 32);
    const u16 *map = palette + 256;
    const u16 *cg = map + w * h;

    // The other plane stays live throughout this upload.
    if (slot_bg1) {
        if (id == TM_INTRO_PRESENTED_BY_SEGA) {
            for (int i = 192; i < 208; i++) title_base_pal[i] = palette[i];
        } else if (id == TM_INTRO_CREATED_BY_SONIC_TEAM) {
            for (int i = 208; i < 224; i++) title_base_pal[i] = palette[i];
        }
        upload(0x2000, cg, size);
        if (id == TM_TITLE_SCREEN_BG) {
            // While the sky rises above the water, the wrapped rows behind
            // the horizon must be transparent. Reserve a blank 4bpp tile.
            for (int i = 0; i < 16; i++) king_kram_write(0);
            for (int i = 0; i < 80; i++)
                if (i != 1) title_base_pal[i] = palette[i];
        }
        int ox = is_logo ? 3 : (w <= 32 ? (32 - (int)w) / 2 : 0);
        int oy = is_logo ? 3 : (h <= 30 ? (30 - (int)h) / 2 : 0);
        king_set_kram_write(0, 1);
        for (int y = 0; y < 64; y++) {
            for (int x = 0; x < 64; x++) {
                int sx = x - ox, sy = y - oy;
                unsigned tile = (sx >= 0 && sx < (int)w && sy >= 0 && sy < (int)h)
                                ? map[sy * w + sx] : 0;
                if (id == TM_TITLE_SCREEN_BG && y < 30) tile = size / 32;
                king_kram_write(tile);
            }
        }
        title_bg1_id = (int)id;
        title_mode_logo8 = (depth == 8);
        title_last_fade = -1;
    } else {
        for (int i = 0; i < 256; i++) {
            title_base_pal[i] = palette[i];
            tetsu_set_palette(i, palette[i]);
        }
        if (id == TM_INTRO_WATER) title_logo_target = palette[1];
        /* For intro water, keep index 0 transparent only on BG1; water sits on BG3.
         * Replace row 31 (white wrap seam) with row 16 (solid deep water blue). */
        upload(0x2a000, cg, size);
        king_set_kram_write(0x21000, 1);
        for (int y = 0; y < 64; y++) {
            for (int x = 0; x < 64; x++) {
                int sx = x & 31;
                int sy = (h == 64) ? y : (y & 31);
                if (id == TM_INTRO_WATER && sy >= 29) sy = 16;
                unsigned tile = (sx < (int)w && sy < (int)h) ? map[sy * w + sx] : 0;
                king_kram_write(tile);
            }
        }
        title_bg3_id = (int)id;
        title_last_fade = -1;
    }
    return 1;
}

static void title_apply_microprogram(unsigned dispCnt)
{
    int want_bg1_8 = title_bg1_id >= 0 && title_mode_logo8 && (dispCnt & 0x0400u);
    int want_bg3_8 = (title_bg3_id == TM_INTRO_WATER);
    int mode_key = (want_bg1_8 ? 1 : 0) | (want_bg3_8 ? 2 : 0);
    if (mode_key == title_bg_mode) return;
    title_bg_mode = mode_key;
    king_disable_microprogram();
    if (want_bg3_8) {
        static u16 code_water[] = {
            KING_CODE_BG1_BATCG_0, KING_CODE_BG1_BATCG_1,
            KING_CODE_NOP, KING_CODE_NOP,
            KING_CODE_NOP, KING_CODE_NOP, KING_CODE_BG1_BAT_0, KING_CODE_NOP,
            KING_CODE_BG3_BATCG_0, KING_CODE_BG3_BATCG_1,
            KING_CODE_BG3_BATCG_2, KING_CODE_BG3_BATCG_3,
            KING_CODE_NOP, KING_CODE_NOP, KING_CODE_BG3_BAT_0, KING_CODE_BG3_BAT_1
        };
        king_write_microprogram(code_water, 0, 16);
    } else if (want_bg1_8) {
        static u16 code_logo[] = {
            KING_CODE_BG1_BATCG_0, KING_CODE_BG1_BATCG_1,
            KING_CODE_BG1_BATCG_2, KING_CODE_BG1_BATCG_3,
            KING_CODE_NOP, KING_CODE_NOP, KING_CODE_BG1_BAT_0, KING_CODE_BG1_BAT_1,
            KING_CODE_BG3_BATCG_0, KING_CODE_BG3_BATCG_1,
            KING_CODE_NOP, KING_CODE_NOP,
            KING_CODE_NOP, KING_CODE_NOP, KING_CODE_BG3_BAT_0, KING_CODE_NOP
        };
        king_write_microprogram(code_logo, 0, 16);
    } else {
        static u16 code_sky[] = {
            KING_CODE_BG1_BATCG_0, KING_CODE_BG1_BATCG_1,
            KING_CODE_NOP, KING_CODE_NOP,
            KING_CODE_NOP, KING_CODE_NOP, KING_CODE_BG1_BAT_0, KING_CODE_NOP,
            KING_CODE_BG3_BATCG_0, KING_CODE_BG3_BATCG_1,
            KING_CODE_NOP, KING_CODE_NOP,
            KING_CODE_NOP, KING_CODE_NOP, KING_CODE_BG3_BAT_0, KING_CODE_NOP
        };
        king_write_microprogram(code_sky, 0, 16);
    }
    king_enable_microprogram();
}

void PcfxTitleBackground(unsigned tilemapId)
{
    if (tilemapId == TM_TITLE_SCREEN_BG && title_bg3_id == TM_INTRO_WATER) {
        title_load_screen(tilemapId, 1, 0);
    } else if (tilemapId == TM_INTRO_WATER || tilemapId == TM_TITLE_SCREEN_BG) {
        title_load_screen(tilemapId, 0, 0);
    } else if (tilemapId == TM_INTRO_PRESENTED_BY_SEGA || tilemapId == TM_INTRO_CREATED_BY_SONIC_TEAM) {
        title_load_screen(tilemapId, 1, 0);
    } else if (tilemapId == TM_LENS_FLARE_BG) {
        title_load_screen(tilemapId, 1, 0);
    } else if (tilemapId == TM_SA2_LOGO_EN || tilemapId == TM_SA2_LOGO_JP) {
        if (title_bg3_id == TM_INTRO_WATER)
            title_load_screen(TM_TITLE_SCREEN_BG, 0, 0);
        title_load_screen(tilemapId, 1, 1);
    }
    title_bg_mode = -1;
}

static int load_title_sprites(void)
{
    if (!load_bank(BINARY_LBA_TITLE_BIN, level_start, level_start + TITLE_BYTES)) return 0;
    const u16 *data = (const u16 *)level_start;
    for (int i = 0; i < 256; i++) tetsu_set_palette(256 + i, data[i]);
    /* Keep piece table safely inside screen_bank+8192 (16 KiB unused until act loads). */
    unsigned piece_bytes = TITLE_PAT_OFFSET - TITLE_PIECE_OFFSET;
    if (piece_bytes > 16384) return 0;
    memcpy(screen_bank + 8192, level_start + TITLE_PIECE_OFFSET, piece_bytes);
    title_pieces = (const __typeof__(*title_pieces) *)(screen_bank + 8192);
    vdc_set_vram_write(VDC1, 0);
    vdc_vram_stream(VDC1);
    const u16 *pats = (const u16 *)(level_start + TITLE_PAT_OFFSET);
    for (unsigned i = 0; i < TITLE_PAT_BYTES / 2; i++) vdc_vram_put(VDC1, pats[i]);
    _Static_assert(sizeof actor_tiles + TITLE_PAT_BYTES <= 0xff00 * 2, "title patterns overlap SAT");
    loaded_character = -1;
    vdc_set_vram_write(VDC0, sizeof actor_tiles / 2);
    vdc_vram_stream(VDC0);
    for (unsigned i = 0; i < TITLE_PAT_BYTES / 2; i++) vdc_vram_put(VDC0, pats[i]);
    return preload_title();
}

/* Re-enter title graphics when returning from Character Select. */
void PcfxReenterTitle(void)
{
    charsel_active = 0;
    coursesel_active = 0;
    menu_active = 0;
    title_bg1_id = title_bg3_id = title_bg_mode = -1;
    title_last_fade = -1;
    tetsu_set_priorities(6, 5, 2, 4, 3, 1, 7);
    load_title_sprites();
}

static int title_menu(Controls *state)
{
    title_bg1_id = title_bg3_id = title_bg_mode = -1;
    title_last_fade = -1;
    charsel_active = 0;
    start_game = 0;
    king_disable_microprogram();
    tetsu_set_priorities(6, 5, 2, 4, 3, 1, 7);
    if (!load_title_sprites()) return 0;

    in_title = 1;
    CreateTitleScreen();
    /* Ensure the initial intro frames are visible immediately. */
    while (!start_game) {
        audio_pump();
        fields++;
        if (menu_active) {
            menus_begin_frame();
            run_game_frame(&state->held, &state->pressed, &state->released);
            menus_end_frame();
            continue;
        }
        if (coursesel_active) {
            coursesel_begin_frame();
            run_game_frame(&state->held, &state->pressed, &state->released);
            coursesel_end_frame();
            continue;
        }
        if (charsel_active) {
            charsel_begin_frame();
            run_game_frame(&state->held, &state->pressed, &state->released);
            charsel_end_frame();
            continue;
        }
        memset(title_lines, 0, sizeof title_lines);
        title_count[0] = title_count[1] = 0;
        run_game_frame(&state->held, &state->pressed, &state->released);
        if (charsel_active || coursesel_active || menu_active) {
            title_count[VDC0] = 0;
            title_commit_sat(VDC0);
            continue;
        }
        title_commit_sat(VDC1);
        title_commit_sat(VDC0);

        unsigned dispCnt, bg1ScrollX, bg1ScrollY, bldCnt, bldAlpha, bldY;
        PcfxReadTitleRegs(&dispCnt, &bg1ScrollX, &bg1ScrollY, &bldCnt, &bldAlpha, &bldY);
        (void)bg1ScrollX;
        // Transfer the sky to the rear plane once it covers all 240 lines.
        if (title_bg1_id == TM_TITLE_SCREEN_BG && bg1ScrollY <= 512 - HEIGHT) {
            title_load_screen(TM_TITLE_SCREEN_BG, 0, 0);
            title_bg1_id = title_bg_mode = -1;
        }
        title_apply_microprogram(dispCnt);
        title_apply_fade(bldCnt, bldAlpha, bldY);

        int panning = title_bg1_id == TM_TITLE_SCREEN_BG;
        unsigned front = panning ? 0x0200u : title_mode_logo8 ? 0x0400u : 0x0100u;
        unsigned rear = title_bg3_id == TM_INTRO_WATER ? 0x0400u : 0x0200u;
        int bg1_on = title_bg1_id >= 0 && (dispCnt & front);
        int bg3_on = panning || (title_bg3_id >= 0 && (dispCnt & rear));
        int bg1_mode = bg1_on ? (KING_BGMODE_BAT | (title_mode_logo8 ? KING_BGMODE_256_PAL : KING_BGMODE_16_PAL)) : 0;
        int bg3_mode = bg3_on ? (KING_BGMODE_BAT | (title_bg3_id == TM_INTRO_WATER ? KING_BGMODE_256_PAL : KING_BGMODE_16_PAL)) : 0;
        king_set_bg_mode(0, bg1_mode, 0, bg3_mode);
        if (title_bg3_id == TM_TITLE_SCREEN_BG) {
            /* TM_TITLE_SCREEN_BG is exactly 256px wide (32 tiles); use x=0 so the
             * GBA 240px centering offset (8px) never wraps the right seam on PC-FX. */
            unsigned sy = bg1ScrollY & 511;
            if (sy > 272) sy = 272;
            king_set_scroll(KING_BG3, 0, sy);
        } else if (title_bg3_id == TM_INTRO_WATER) {
            king_set_scroll(KING_BG3, (fields * 2) & 511, panning ? bg1ScrollY & 511 : 0);
        }
        king_set_scroll(KING_BG1, 0, panning ? bg1ScrollY & 511 : 0);
    }
    in_title = 0;
    charsel_active = 0;
    coursesel_active = 0;
    menu_active = 0;
    king_disable_microprogram();
    static u16 terrain_fetch[] = {
        KING_CODE_BG1_BATCG_0, KING_CODE_BG1_BATCG_1,
        KING_CODE_BG2_BATCG_0, KING_CODE_BG2_BATCG_1,
        KING_CODE_NOP, KING_CODE_NOP, KING_CODE_BG1_BAT_0, KING_CODE_BG2_BAT_0,
        KING_CODE_BG0_BATCG_0, KING_CODE_BG0_BATCG_1,
        KING_CODE_BG3_BATCG_0, KING_CODE_BG3_BATCG_1,
        KING_CODE_NOP, KING_CODE_NOP, KING_CODE_BG0_BAT_0, KING_CODE_BG3_BAT_0
    };
    king_write_microprogram(terrain_fetch, 0, 16);
    tetsu_set_priorities(6, 4, 2, 5, 3, 1, 7);
    for (unsigned i = 0; i < sizeof actor_colors / 2; i++) tetsu_set_palette(256 + i, actor_colors[i]);
    return 1;
}
