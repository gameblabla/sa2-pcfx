#pragma once

/*
 * Native PC-FX presentation profile for SA2 Special Stages.
 * Loads the zone's sky (BG3) and perspective floor tilemap (BG0) from
 * screens.bin into KING with no runtime tile conversion.
 */

static int special_active;

void PcfxSpecialStageEnter(int zone)
{
    if (zone < 0 || zone >= 7) zone = 0;
    static const unsigned short skys[7] = {
        TM_SPECIAL_STAGE_1_BG, TM_SPECIAL_STAGE_2_BG, TM_SPECIAL_STAGE_3_BG,
        TM_SPECIAL_STAGE_4_BG, TM_SPECIAL_STAGE_5_BG, TM_SPECIAL_STAGE_6_BG,
        TM_SPECIAL_STAGE_7_BG,
    };
    static const unsigned short floors[7] = {
        TM_SPECIAL_STAGE_1, TM_SPECIAL_STAGE_2, TM_SPECIAL_STAGE_3,
        TM_SPECIAL_STAGE_4, TM_SPECIAL_STAGE_5, TM_SPECIAL_STAGE_6,
        TM_SPECIAL_STAGE_7,
    };
    effects_timer_stop();
    king_disable_microprogram();
    unsigned sky_id = skys[zone];
    unsigned floor_id = floors[zone];

    /* Load sky into KING BG3 (0x21000 BAT, 0x2a000 CG). */
    unsigned sb = screens[sky_id].bytes;
    if (sb >= 2048 && sb <= 0x54000 &&
        load_bank(BINARY_LBA_SCREENS_BIN + screens[sky_id].sector, level_start, level_start + sb)) {
        unsigned w = read32(level_start), h = read32(level_start + 4);
        unsigned size = read32(level_start + 12);
        const u16 *pal = (const u16 *)(level_start + 32);
        const u16 *map = pal + 256;
        const u16 *cg = map + w * h;
        for (int i = 0; i < 256; i++) tetsu_set_palette(i, pal[i]);
        upload(0x2a000, cg, size);
        for (int y = 0; y < 64; y++)
            for (int x = 0; x < 64; x++)
                put(0x21000 + y * 64 + x, map[(y % h) * w + (x % w)]);
    }

    /* Load floor pattern into KING BG0 (0x20000 BAT, 0x22000 CG). */
    unsigned fb = screens[floor_id].bytes;
    if (fb >= 2048 && fb <= 0x54000 &&
        load_bank(BINARY_LBA_SCREENS_BIN + screens[floor_id].sector, level_start, level_start + fb)) {
        unsigned w = read32(level_start), h = read32(level_start + 4);
        unsigned size = read32(level_start + 12);
        const u16 *pal = (const u16 *)(level_start + 32);
        const u16 *map = pal + 256;
        const u16 *cg = map + w * h;
        if (size <= 0x10000u) {
            for (int i = 16; i < 256; i++) tetsu_set_palette(i, pal[i]);
            upload(0x22000, cg, size);
            for (int y = 0; y < 64; y++)
                for (int x = 0; x < 64; x++)
                    put(0x20000 + y * 64 + x, map[(y % h) * w + (x % w)]);
        }
    }

    int mode = KING_BGMODE_BAT | KING_BGMODE_16_PAL;
    king_set_bg_mode(mode, 0, 0, mode);
    king_set_bg_prio(2, 4, 3, 1, 0);
    tetsu_set_priorities(6, 5, 2, 0, 0, 1, 7);
    king_set_scroll(KING_BG0, 0, 0);
    king_set_scroll(KING_BG3, 0, 0);
    king_enable_microprogram();
    special_active = 1;
}

void PcfxSpecialStageScroll(int sky_x, int floor_x, int floor_y)
{
    if (!special_active) return;
    king_set_scroll(KING_BG3, sky_x & 511, 0);
    king_set_scroll(KING_BG0, floor_x & 511, floor_y & 511);
}

void PcfxSpecialStageExit(void)
{
    special_active = 0;
}
