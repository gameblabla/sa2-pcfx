#pragma once
#include "../build/title.h"
#ifndef BINARY_LBA_TITLE_BIN
#define BINARY_LBA_TITLE_BIN 0
#endif

extern void CreateTitleScreen(void);
extern void CreateTitleScreenAndSkipIntro(void);
extern void CreateTitleScreenAtPlayModeMenu(void);
extern void CreateTitleScreenAtSinglePlayerMenu(void);
extern unsigned PcfxTitleLogo(void);
extern void PcfxReadTitleRegs(unsigned *dispCnt, unsigned *phase, unsigned *bg1ScrollY, unsigned *bg0ScrollY,
                              unsigned *bldCnt, unsigned *bldAlpha, unsigned *bldY);

enum { START_NONE, START_STORY, START_DEMO };
static int start_game;
static int title_request; // Title entry point plus one, asked for by a stage or a scene.
static int title_mode_logo8;
static int title_bg1_id = -1, title_bg3_id = -1;
static int title_bg_mode = -1;
static u16 title_base_pal[256];
static int title_last_fade = -1;
static unsigned title_credit;
static const struct { u16 pat; u8 x, y; } *title_pieces;

/* Staged during the game tick and latched strictly at the start of VBlank
 * (inside PcfxVBlankCommit) so KING microprogram / water-page switches never
 * fire mid-scanline and cause a stray black horizontal line. */
static int pending_title_mode_key = -1;
static int pending_title_bg1_mode, pending_title_bg3_mode;
static int pending_title_water;
static unsigned pending_title_water_bat;
static unsigned pending_title_bg3_sy, pending_title_bg1_sy;
static unsigned pending_title_bldCnt, pending_title_bldAlpha, pending_title_bldY;
static int pending_title_fade_valid;

// Blending the palette takes longer than vertical blank. Work it out during the
// picture and only write the result in the blank.
static LOW_RAM u16 fade_pal[512]; // fade_ready counts the colors to write.

static void fade_commit(void)
{
    if (!fade_ready) return;
    palette_busy = 1;
    tetsu_set_palette_n(0, fade_pal, (unsigned)fade_ready);
    palette_busy = 0;
    fade_ready = 0;
}

static void fade_prepare(unsigned bldCnt, unsigned bldAlpha, unsigned bldY)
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
    } else if (eff == 1u && title_mode_logo8 && (bldCnt & 4)) {
        unsigned eva = bldAlpha & 31u;
        if (eva > 16u) eva = 16u;
        key = (int)(0x10000u | eva);
    } else {
        key = 0;
    }
    if (key == title_last_fade) return;
    title_last_fade = key;
    fade_ready = 512;

    unsigned mode = (unsigned)key >> 16;
    unsigned amt = (unsigned)key & 31u;
    // The labels and birds fade with the picture when the game says so.
    unsigned dim = mode >= 2u && (bldCnt & 0x10) ? amt : 0;
    for (int i = 0; i < 256; i++)
        fade_pal[256 + i] = blend_yuv(sprite_pal[i], mode == 2u ? 0xfd88u : 0x0088u, dim);
    if (key == 0) {
        for (int i = 0; i < 256; i++) fade_pal[i] = title_base_pal[i];
        return;
    }
    if (mode == 2u) {
        /* Lighten (white flash on lens flare transition). */
        for (int i = 0; i < 256; i++) fade_pal[i] = blend_yuv(title_base_pal[i], 0xfd88u, amt);
    } else if (mode == 3u) {
        /* Darken. */
        for (int i = 0; i < 256; i++) fade_pal[i] = blend_yuv(title_base_pal[i], 0x0288u, amt);
    } else if (mode == 1u) {
        // Restore the sky after the preceding flash before fading in the logo.
        for (int i = 0; i < 80; i++) fade_pal[i] = title_base_pal[i];
        // The middle of the sky behind the title uses bank 2, color 1.
        for (int i = 80; i < 256; i++)
            fade_pal[i] = blend_yuv(title_base_pal[33], title_base_pal[i], amt);
    }
}

/* Defined in charsel.h / coursesel.h (included right after title.h). */
static u16 menu_backdrop;
static int charsel_active, coursesel_active, menu_active, cutscene_active;
static int menu_screen(void) { return charsel_active || coursesel_active || menu_active; }
static void charsel_begin_frame(void);
static void charsel_end_frame(void);
static void coursesel_begin_frame(void);
static void coursesel_end_frame(void);
static void menus_begin_frame(void);
static void menus_end_frame(void);

void PcfxStartLocal(void) { PcfxLocal = 1; start_game = START_STORY; }
void PcfxStartStory(void) { start_game = START_STORY; }
void PcfxStartDemo(void) { start_game = START_DEMO; }

int PcfxTitleRequest(unsigned entry)
{
    if (in_title) return 0;
    title_request = (int)entry + 1;
    return 1;
}

static void draw_title_frame(unsigned anim, unsigned variant, int x, int y, unsigned pal_or_dim, int is_title_label)
{
    if (!title_pieces) return;
    for (unsigned i = 0; i < sizeof labels / sizeof *labels; i++) {
        const __typeof__(*labels) *f = labels + i;
        if (f->anim != anim || f->variant != variant) continue;
        if (anim == 830) {
            x = (WIDTH - f->w) / 2;
            y = HEIGHT - f->h - 18; // CRTs hide the lines below 224.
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
            if (!sprite_queue(VDC1, sx, sy, p->pat, pal))
                sprite_queue(VDC0, sx, sy, p->pat + VDC0_PLAYER, pal);
        }
        break;
    }
}

void PcfxTitleSprite(unsigned anim, unsigned variant, int x, int y, unsigned selected)
{
    draw_title_frame(anim, variant, x, y, selected, 1);
}

// CD reads stop CD-DA. Fetch the entire title range before playback.
static int preload_title(void)
{
    unsigned bytes = (screens[TM_SA2_LOGO_EN].sector - screens[TM_TITLE_SCREEN_BG].sector) * 2048
        + screens[TM_SA2_LOGO_EN].bytes;
    return bytes <= 0x54000 && load_bank(BINARY_LBA_SCREENS_BIN + screens[TM_TITLE_SCREEN_BG].sector,
                                       level_start, level_start + bytes);
}

static COLD int title_load_screen(unsigned id, int slot_bg1, int is_logo)
{
    unsigned bytes = screens[id].bytes;
    const u8 *data = level_start + (screens[id].sector - screens[TM_TITLE_SCREEN_BG].sector) * 2048;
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
        if (is_logo) {
            for (int i = 80; i < 256; i++) title_base_pal[i] = palette[i];
        }
        upload(0x2000, cg, size);
        // The flare's first tile is opaque. Pad its map with a separate
        // transparent character, also used below the island horizon.
        unsigned blank = size / (depth * 8);
        for (unsigned i = 0; i < depth*4; i++) king_kram_write(0);
        if (id == TM_TITLE_SCREEN_BG) {
            for (int i = 0; i < 80; i++)
                title_base_pal[i] = palette[i];
        }
        // The GBA centres the logo in 240 pixels: one tile more for 256.
        int ox = is_logo ? 4 : 0;
        int oy = is_logo ? 3 : 0;
        king_set_kram_write(0, 1);
        for (int y = 0; y < 64; y++) {
            for (int x = 0; x < 64; x++) {
                int sx = x - ox, sy = y - oy;
                unsigned tile = (sx >= 0 && sx < (int)w && sy >= 0 && sy < (int)h)
                                ? map[sy * w + sx] : blank;
                if (id == TM_TITLE_SCREEN_BG && y < 30) tile = blank;
                king_kram_write(tile);
            }
        }
        title_credit = 0;
        title_bg1_id = (int)id;
        title_mode_logo8 = (depth == 8);
        title_last_fade = -1;
    } else {
        // The next fade commit writes these in vertical blank.
        for (int i = 0; i < 256; i++) title_base_pal[i] = palette[i];
        if (id == TM_INTRO_WATER) {
            king_set_bg_size(KING_BG3, KING_BGSIZE_256, KING_BGSIZE_256, 0, 0);
        } else {
            king_set_bg_size(KING_BG3, KING_BGSIZE_512, KING_BGSIZE_512, 0, 0);
            // A frame queued before this load would move the plane back.
            pending_title_water = 0;
            king_set_bat_cg_addr(KING_BG3, 0x21000 >> 10, 0x2a000 >> 10);
            upload(0x2a000, cg, size);
            king_set_kram_write(0x21000, 1);
            for (unsigned y = 0; y < 64; y++)
                for (unsigned x = 0; x < 64; x++)
                    king_kram_write(map[y * 32 + (x & 31)]);
        }
        title_bg3_id = (int)id;
        title_last_fade = -1;
    }
    return 1;
}

static void title_write_microprogram_key(int mode_key)
{
    if (mode_key == title_bg_mode) return;
    title_bg_mode = mode_key;
    int want_bg1_8 = mode_key & 1;
    int low_water = mode_key & 2;
    king_disable_microprogram();
    if (low_water) {
        static u16 code_water[] = {
            KING_CODE_BG1_BATCG_0, KING_CODE_BG1_BATCG_1,
            KING_CODE_BG3_BATCG_0, KING_CODE_BG3_BATCG_1,
            KING_CODE_NOP, KING_CODE_NOP, KING_CODE_BG1_BAT_0, KING_CODE_BG3_BAT_0,
            KING_CODE_NOP, KING_CODE_NOP, KING_CODE_NOP, KING_CODE_NOP,
            KING_CODE_NOP, KING_CODE_NOP, KING_CODE_NOP, KING_CODE_NOP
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

static void scene_commit(void);
static void cutscene_commit(void);
void PcfxVBlankCommit(void)
{
    if (scene_active) scene_commit();
    else if (cutscene_active) cutscene_commit();
    if (!in_title || menu_screen()) fade_commit();
    if (!in_title || !pending_title_valid || menu_screen())
        return;
    pending_title_valid = 0;
    title_write_microprogram_key(pending_title_mode_key);
    if (pending_title_water) {
        king_set_bat_cg_addr(KING_BG3, pending_title_water_bat, pending_title_water_bat + 1);
    }
    king_set_bg_mode(0, pending_title_bg1_mode, 0, pending_title_bg3_mode);
    king_set_scroll(KING_BG3, 0, pending_title_bg3_sy);
    king_set_scroll(KING_BG1, 0, pending_title_bg1_sy);
    if (pending_title_fade_valid) {
        pending_title_fade_valid = 0;
        fade_commit();
    }
}

static void title_apply_microprogram(unsigned dispCnt, unsigned phase)
{
    int want_bg1_8 = title_bg1_id >= 0 && title_mode_logo8 && (dispCnt & 0x0400u);
    int low_water = title_bg3_id == TM_INTRO_WATER && phase >= 8;
    pending_title_mode_key = (want_bg1_8 ? 1 : 0) | (low_water ? 2 : 0);
}

void PcfxTitleBackground(unsigned tilemapId)
{
    if (tilemapId == TM_TITLE_SCREEN_BG && title_bg3_id == TM_INTRO_WATER) {
        title_load_screen(tilemapId, 1, 0);
    } else if (tilemapId == TM_INTRO_WATER || tilemapId == TM_TITLE_SCREEN_BG) {
        title_load_screen(tilemapId, 0, 0);
    } else if (tilemapId == TM_INTRO_PRESENTED_BY_SEGA || tilemapId == TM_INTRO_CREATED_BY_SONIC_TEAM) {
        title_credit = tilemapId;
    } else if (tilemapId == TM_LENS_FLARE_BG) {
        title_load_screen(tilemapId, 1, 0);
    } else if (tilemapId == TM_SA2_LOGO_EN || tilemapId == TM_SA2_LOGO_JP) {
        if (title_bg3_id == TM_INTRO_WATER) {
            // RUN cut the intro short. Wait out the picture, then load
            // behind the white the title fades in from.
            game_screen_wait_frame();
            king_disable_microprogram();
            blank_sprites();
            tetsu_set_palette(0, 0xfd88);
            title_load_screen(TM_TITLE_SCREEN_BG, 0, 0);
        }
        title_load_screen(tilemapId, 1, 1);
    }
    title_bg_mode = -1;
}

static COLD int load_title_sprites(int intro)
{
    if (!load_bank(BINARY_LBA_TITLE_BIN, level_start, level_start + TITLE_BYTES)) return 0;
    const u16 *data = (const u16 *)level_start;
    for (int i = 0; i < 256; i++) set_sprite_color(i, data[i]);
    /* Keep piece table safely inside screen_bank+8192 (16 KiB unused until act loads). */
    unsigned piece_bytes = TITLE_PAT_OFFSET - TITLE_PIECE_OFFSET;
    if (piece_bytes > sizeof screen_bank - 8192) return 0;
    memcpy(screen_bank + 8192, level_start + TITLE_PIECE_OFFSET, piece_bytes);
    title_pieces = (const __typeof__(*title_pieces) *)(screen_bank + 8192);
    vdc_set_vram_write(VDC1, 0);
    vdc_vram_stream(VDC1);
    const u16 *pats = (const u16 *)(level_start + TITLE_PAT_OFFSET);
    for (unsigned i = 0; i < TITLE_PAT_BYTES / 2; i++) vdc_vram_put(VDC1, pats[i]);
    _Static_assert(VDC0_PLAYER * 128 + TITLE_PAT_BYTES <= 0xff00 * 2, "title patterns overlap SAT");
    loaded_character = -1;
    vdc_set_vram_write(VDC0, VDC0_PLAYER * 64);
    vdc_vram_stream(VDC0);
    for (unsigned i = 0; i < TITLE_PAT_BYTES / 2; i++) vdc_vram_put(VDC0, pats[i]);
    if (!intro) return preload_title();
    // A phase is a 2 KiB BAT and 30 KiB of native patterns. Eight fit
    // above the half-page boundary, three between BG1 and the ADPCM bank.
    unsigned lba = BINARY_LBA_TITLE_BIN + TITLE_BYTES / 2048;
    if (!load_bank(lba, level_start, level_start + 8*32768)) return 0;
    upload(0x20000, (const u16 *)level_start, 8*32768);
    if (!load_bank(lba + 128, level_start, level_start + 3*32768)) return 0;
    upload(0x6000, (const u16 *)level_start, 3*32768);
    return preload_title();
}

/* Re-enter title graphics when returning from Character Select. */
void PcfxReenterTitle(void)
{
    pending_title_valid = 0;
    begin_screen_load();
    resident_actors_sector = -1;
    charsel_active = 0;
    coursesel_active = 0;
    menu_active = 0;
    title_bg1_id = title_bg3_id = title_bg_mode = -1;
    title_last_fade = -1;
    tetsu_set_priorities(6, 5, 2, 4, 3, 1, 7);
    if (!load_title_sprites(0)) { errors |= 0x800; return; }
    title_load_screen(TM_TITLE_SCREEN_BG, 0, 0);
    title_load_screen(PcfxTitleLogo(), 1, 1);
}

static int title_menu(Controls *state, int entry)
{
    title_bg1_id = title_bg3_id = title_bg_mode = -1;
    title_last_fade = -1;
    charsel_active = 0;
    start_game = 0;
    // The loading screen stays up until the first picture's microprogram.
    if (!boot_loading) king_disable_microprogram();
    boot_loading = 0;
    tetsu_set_priorities(6, 5, 2, 4, 3, 1, 7);
    audio_load_bank(SFX_MENU);
    if (!load_title_sprites(!entry)) return 0;

    // Allow Tetsu to mix the VDC credits and flare over the KING scene.
    int banks[16];
    for (int i = 0; i < 16; i++) banks[i] = 1;
    tetsu_set_cellophane_sprites(banks);
    title_mode_logo8 = 0;
    in_title = 1;
    if (entry) {
        title_load_screen(TM_TITLE_SCREEN_BG, 0, 0);
        title_load_screen(PcfxTitleLogo(), 1, 1);
    }
    if (entry == 0) CreateTitleScreen();
    else if (entry == 1) CreateTitleScreenAndSkipIntro();
    else if (entry == 2) CreateTitleScreenAtPlayModeMenu();
    else CreateTitleScreenAtSinglePlayerMenu();
    /* Ensure the initial intro frames are visible immediately. */
    while (!start_game) {
        audio_pump();
        fields++;
        if (menu_active) {
            unsigned generation = screen_generation;
            menus_begin_frame();
            run_game_frame(&state->held, &state->pressed, &state->released);
            if (generation == screen_generation) menus_end_frame();
            continue;
        }
        if (coursesel_active) {
            unsigned generation = screen_generation;
            coursesel_begin_frame();
            run_game_frame(&state->held, &state->pressed, &state->released);
            if (generation == screen_generation) coursesel_end_frame();
            continue;
        }
        if (charsel_active) {
            unsigned generation = screen_generation;
            charsel_begin_frame();
            run_game_frame(&state->held, &state->pressed, &state->released);
            if (generation == screen_generation) charsel_end_frame();
            continue;
        }
        sprite_begin();
        run_game_frame(&state->held, &state->pressed, &state->released);
        if (charsel_active || coursesel_active || menu_active) {
            pending_title_valid = 0;
            sprite_count[VDC0] = 0;
            sprite_commit_sat(VDC0);
            continue;
        }
        unsigned dispCnt, phase, bg1ScrollY, bg0ScrollY, bldCnt, bldAlpha, bldY;
        PcfxReadTitleRegs(&dispCnt, &phase, &bg1ScrollY, &bg0ScrollY, &bldCnt, &bldAlpha, &bldY);
        int credit = title_credit && (dispCnt & 0x100);
        int flare = title_bg1_id == TM_LENS_FLARE_BG && (bldCnt & 0xd0) == 0x50;
        if (credit) draw_title_frame(title_credit, 0, WIDTH/2, HEIGHT/2, 0, 0);
        if (credit || flare) {
            unsigned a = ((bldAlpha & 31) + 1)/2;
            if (a > 8) a = 8;
            unsigned b = flare ? 8 : 8-a;
            tetsu_set_cellophane_coeffs(1, a, a, a, b, b, b);
        }
        tetsu_set_cellophane_control(0, 0, 0, credit || flare, 0, 0, 0, 0, 0);

        // Transfer the sky to the rear plane once it covers all 240 lines.
        if (title_bg1_id == TM_TITLE_SCREEN_BG && bg1ScrollY <= 512 - HEIGHT) {
            pending_title_valid = 0;
            title_load_screen(TM_TITLE_SCREEN_BG, 0, 0);
            title_bg1_id = title_bg_mode = -1;
        }
        title_apply_microprogram(dispCnt, phase);

        int panning = title_bg1_id == TM_TITLE_SCREEN_BG;
        unsigned front = panning ? 0x0200u : title_mode_logo8 ? 0x0400u : 0x0100u;
        unsigned rear = title_bg3_id == TM_INTRO_WATER ? 0x0400u : 0x0200u;
        int bg1_on = title_bg1_id >= 0 && (dispCnt & front);
        int bg3_on = panning || (title_bg3_id >= 0 && (dispCnt & rear));
        int bg1_mode = bg1_on ? (KING_BGMODE_BAT | (title_mode_logo8 ? KING_BGMODE_256_PAL : KING_BGMODE_16_PAL)) : 0;
        int bg3_mode = bg3_on ? (KING_BGMODE_BAT | KING_BGMODE_16_PAL) : 0;
        unsigned bg3_sy = 0;
        int is_water = (title_bg3_id == TM_INTRO_WATER);
        if (title_bg3_id == TM_TITLE_SCREEN_BG) {
            /* TM_TITLE_SCREEN_BG is exactly 256px wide (32 tiles); use x=0 so the
             * GBA 240px centering offset (8px) never wraps the right seam on PC-FX. */
            bg3_sy = bg1ScrollY & 511;
            if (bg3_sy > 272) bg3_sy = 272;
        } else if (is_water) {
            pending_title_water_bat = phase < 8 ? 128 + phase*16 : 24 + (phase-8)*16;
            bg3_sy = panning ? bg1ScrollY & 255 : 0;
        }
        unsigned scroll = panning ? bg1ScrollY : title_bg1_id == TM_LENS_FLARE_BG ? bg0ScrollY : 0;
        pending_title_water = is_water;
        pending_title_bg1_mode = bg1_mode;
        pending_title_bg3_mode = bg3_mode;
        pending_title_bg3_sy = bg3_sy;
        pending_title_bg1_sy = scroll & 511;
        pending_title_bldCnt = bldCnt;
        pending_title_bldAlpha = bldAlpha;
        pending_title_bldY = bldY;
        pending_title_fade_valid = 1;
        pending_title_valid = 1;
        // A new screen has no microprogram yet. Start it between two pictures.
        if (title_bg_mode < 0) {
            fade_prepare(bldCnt, bldAlpha, bldY);
            game_screen_wait_frame();
            PcfxVBlankCommit();
        }
        // Switch the water page before the two slow SAT transfers.
        sprite_commit_sat(VDC1);
        sprite_commit_sat(VDC0);
    }
    pending_title_valid = 0;
    begin_screen_load();
    resident_actors_sector = -1;
    in_title = 0;
    charsel_active = 0;
    coursesel_active = 0;
    menu_active = 0;
    return 1;
}
