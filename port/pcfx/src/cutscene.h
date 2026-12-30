#pragma once

/*
 * Character unlock slide cutscenes (Cream, Tails, Knuckles) driven directly
 * from SA2's level_endings.c tasks using the offline-baked tilemaps already
 * stored in build/screens.bin (TM_STORYFRAME_* and dialogue banners).
 */

static int cutscene_active;
static int cutscene_bg_ids[3] = { -1, -1, -1 };

static int cutscene_load_bg(unsigned id, unsigned bat_addr, unsigned cg_addr, int copy_pal)
{
    if (id >= sizeof screens / sizeof screens[0]) return 0;
    unsigned bytes = screens[id].bytes;
    if (bytes < 544 || bytes > 0x54000 ||
        !load_bank(BINARY_LBA_SCREENS_BIN + screens[id].sector, level_start, level_start + bytes))
        return 0;
    unsigned w = read32(level_start), h = read32(level_start + 4);
    unsigned size = read32(level_start + 12);
    if (!w || !h || w > 64 || h > 64 || size > bytes - 544 - w * h * 2) return 0;
    const u16 *palette = (const u16 *)(level_start + 32);
    const u16 *map = palette + 256;
    const u16 *cg = map + w * h;
    if (copy_pal) {
        for (int i = 1; i < 256; i++) tetsu_set_palette(i, palette[i]);
        menu_backdrop = palette[0];
    }
    upload(cg_addr, cg, size);
    int ox = (w == 30) ? 1 : 0;
    int oy = (h == 20) ? 5 : (h <= 6 ? (24 - (int)h) : 0);
    king_set_kram_write(bat_addr, 1);
    king_kram_stream();
    for (int y = 0; y < 64; y++) {
        int sy = y - oy;
        for (int x = 0; x < 64; x++) {
            int sx = x - ox;
            u16 tile = 0;
            if (sy >= 0 && sy < (int)h && sx >= 0 && sx < (int)w)
                tile = map[sy * w + sx];
            else if (copy_pal && w == 30 && h == 20) {
                int cy = sy < 0 ? 0 : (sy >= (int)h ? (int)h - 1 : sy);
                int cx = sx < 0 ? 0 : (sx >= (int)w ? (int)w - 1 : sx);
                tile = map[cy * w + cx];
            }
            king_kram_put(tile);
        }
    }
    return 1;
}

void PcfxCutsceneEnter(void)
{
    effects_timer_stop();
    begin_screen_load();
    resident_act = -1;
    resident_actors_sector = -1;
    cutscene_active = 1;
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
    king_set_scroll(KING_BG0, 0, 0);
    king_set_scroll(KING_BG1, 0, 0);
    king_set_scroll(KING_BG3, 0, 0);
}

void PcfxCutsceneBg(unsigned bg_id, unsigned tilemap_id)
{
    if (!cutscene_active) PcfxCutsceneEnter();
    if (bg_id > 2 || cutscene_bg_ids[bg_id] == (int)tilemap_id) return;
    cutscene_bg_ids[bg_id] = (int)tilemap_id;
    int mode = KING_BGMODE_BAT | KING_BGMODE_16_PAL;
    if (bg_id == 2) {
        cutscene_load_bg(tilemap_id, 0x21000, 0x2a000, 1);
    } else if (bg_id == 1) {
        cutscene_load_bg(tilemap_id, 0x00000, 0x02000, 0);
        king_set_bg_mode(0, mode, 0, mode);
    } else {
        cutscene_load_bg(tilemap_id, 0x20000, 0x22000, 0);
        king_set_bg_mode(mode, mode, 0, mode);
    }
    reveal_menu(menu_backdrop);
}

void PcfxCutsceneExit(void)
{
    cutscene_active = 0;
    cutscene_bg_ids[0] = cutscene_bg_ids[1] = cutscene_bg_ids[2] = -1;
}
