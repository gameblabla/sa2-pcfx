#pragma once

/*
 * Character unlock slide cutscenes (Cream, Tails, Knuckles) driven directly
 * from SA2's level_endings.c tasks using the offline-baked tilemaps already
 * stored in build/screens.bin (TM_STORYFRAME_* and dialogue banners).
 */

static int cutscene_bg_ids[3] = { -1, -1, -1 };

// KING planes for GBA BG0 (unlock caption), BG1 (dialogue) and BG2 (slide).
// The 240x160 picture sits one tile in and five tiles down. BG0 does not wrap
// at 512 like the others, it shows its sub-screen there. Keep its scroll positive.
static const struct { u16 bat, cg, row; } cutscene_planes[3] = {
    { 0x20000 >> 10, 0x22000 >> 10, 10 },   // GBA scroll -36, moved up four lines
    { 0x00000 >> 10, 0x02000 >> 10, 20 },   // GBA scroll -120
    { 0x21000 >> 10, 0x2a000 >> 10, 5 },
};

// Four consecutive slides and five localized captions share the act arena.
static unsigned cutscene_first[2];

static const u8 *cutscene_bank(unsigned bg)
{
    unsigned group = bg != 2;
    unsigned id = cutscene_bg_ids[bg];
    return level_start + group * 0x10000 + (screens[id].sector - screens[cutscene_first[group]].sector) * 2048;
}

static int cutscene_preload(unsigned group, unsigned first, unsigned count)
{
    if (first > sizeof screens / sizeof screens[0] - count) return 0;
    unsigned sector = screens[first].sector, bytes = 0;
    for (unsigned i = first; i < first + count; i++) {
        if (screens[i].sector != sector + bytes / 2048 || screens[i].bytes < 544 || screens[i].bytes > 0x4000)
            return 0;
        bytes += screens[i].bytes;
    }
    u8 *bank = level_start + group * 0x10000;
    cutscene_first[group] = first;
    return bytes <= 0x10000 && load_bank(BINARY_LBA_SCREENS_BIN + sector, bank, bank + bytes);
}

static int cutscene_select_bg(unsigned bg, unsigned id)
{
    unsigned first = cutscene_first[bg != 2];
    if (id - first >= (bg == 2 ? 4u : 5u)) return 0;
    cutscene_bg_ids[bg] = id;
    unsigned bytes = screens[id].bytes;
    const u8 *bank = cutscene_bank(bg);
    unsigned w = read32(bank), h = read32(bank + 4), size = read32(bank + 12);
    return w == 30 && h && h <= 20 && w * h * 2 <= bytes - 544 && size <= bytes - 544 - w * h * 2;
}

static COLD void cutscene_upload(unsigned bg)
{
    const u8 *bank = cutscene_bank(bg);
    unsigned w = read32(bank), size = read32(bank + 12);
    int h = read32(bank + 4), top = cutscene_planes[bg].row;
    const u16 *palette = (const u16 *)(bank + 32), *map = palette + 256, *cg = map + w * h;
    unsigned cg_addr = cutscene_planes[bg].cg << 10;
    // Pattern 0 is ordinary art. Captions need a blank one around them.
    static const u16 blank[16];
    unsigned empty = size / 32;
    upload(cg_addr, cg, size);
    upload(cg_addr + size / 2, blank, sizeof blank);
    if (bg == 2) memcpy(title_base_pal, palette, sizeof title_base_pal);
    king_set_kram_write(cutscene_planes[bg].bat << 10, 1);
    king_kram_stream();
    for (int y = 0; y < 64; y++) {
        for (int x = 0; x < 64; x++) {
            int sx = x - 1, sy = y - top;
            if (bg == 2) {
                // Extend the border color of the slide to the PC-FX picture.
                sx = sx < 0 ? 0 : sx >= (int)w ? (int)w - 1 : sx;
                sy = sy < 0 ? 0 : sy >= h ? h - 1 : sy;
            }
            int inside = sx >= 0 && sx < (int)w && sy >= 0 && sy < h;
            king_kram_put(inside ? map[sy * w + sx] : empty);
        }
    }
}

static void cutscene_fade(void)
{
    unsigned control, alpha, brightness;
    PcfxReadBlend(&control, &alpha, &brightness);
    fade_prepare(control, alpha, brightness);
}

COLD void PcfxCutsceneEnter(unsigned slide, unsigned dialogue)
{
    begin_screen_load();
    resident_act = -1;
    resident_actors_sector = -1;
    cutscene_active = cutscene_preload(0, slide, 4) && cutscene_preload(1, dialogue, 5);
    if (!cutscene_active) { errors |= 0x4000; return; }
    cutscene_bg_ids[0] = cutscene_bg_ids[1] = cutscene_bg_ids[2] = -1;

    static u16 cs_code[] = {
        KING_CODE_BG1_BATCG_0, KING_CODE_BG1_BATCG_1,
        KING_CODE_NOP, KING_CODE_NOP,
        KING_CODE_NOP, KING_CODE_NOP, KING_CODE_BG1_BAT_0, KING_CODE_NOP,
        KING_CODE_BG0_BATCG_0, KING_CODE_BG0_BATCG_1,
        KING_CODE_BG3_BATCG_0, KING_CODE_BG3_BATCG_1,
        KING_CODE_NOP, KING_CODE_NOP, KING_CODE_BG0_BAT_0, KING_CODE_BG3_BAT_0
    };
    king_write_microprogram(cs_code, 0, 16);
    int mode = KING_BGMODE_BAT | KING_BGMODE_16_PAL;
    king_set_bg_mode(0, mode, 0, mode);
    king_set_bg_prio(2, 4, 3, 1, 0);
    tetsu_set_priorities(6, 5, 2, 4, 3, 1, 7);
    const king_bg planes[] = {KING_BG0, KING_BG1, KING_BG3};
    for (unsigned i = 0; i < 3; i++) {
        king_set_bg_size(planes[i], KING_BGSIZE_512, KING_BGSIZE_512, 0, 0);
        king_set_bat_cg_addr(planes[i], cutscene_planes[i].bat, cutscene_planes[i].cg);
        king_set_scroll(planes[i], 0, i ? 0 : 4);
    }
}

void PcfxCutsceneBg(unsigned bg_id, unsigned tilemap_id)
{
    if (!cutscene_active) return;
    if (bg_id > 2 || cutscene_bg_ids[bg_id] == (int)tilemap_id) return;
    if (!cutscene_select_bg(bg_id, tilemap_id)) { errors |= 0x4000; return; }
    // The engine draws the caption before its slide. Show both at once.
    if (bg_id == 1) return;
    game_screen_wait_frame();
    king_disable_microprogram();
    for (unsigned i = 0; i < 256; i++) tetsu_set_palette(i, 0x0088);
    int mode = KING_BGMODE_BAT | KING_BGMODE_16_PAL;
    if (bg_id == 2) {
        cutscene_upload(1);
        cutscene_upload(2);
    } else {
        cutscene_upload(0);
    }
    king_set_bg_mode(bg_id ? 0 : mode, mode, 0, mode);
    game_screen_wait_frame();
    title_last_fade = -1;
    cutscene_fade();
    fade_commit();
    king_enable_microprogram();
    menu_pending = 0;
}

void PcfxCutsceneExit(void)
{
    cutscene_active = 0;
    fade_ready = 0;
    cutscene_bg_ids[0] = cutscene_bg_ids[1] = cutscene_bg_ids[2] = -1;
}
