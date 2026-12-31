#pragma once
#include "../build/charsel.h"
#ifndef BINARY_LBA_CHARSEL_BIN
#define BINARY_LBA_CHARSEL_BIN 0
#endif

extern void PcfxReadCharSelectScroll(int *bg0y, int *bg2x, int *bg2y);

typedef struct {
    unsigned key;
    u16 anim, w, h, first, count;
    u8 pal, reserved;
} CharSelFrame;

typedef struct {
    u16 pat;
    u8 x, y, cg, pad;
} CharSelPiece;

static const CharSelFrame *cs_frames;
static const CharSelPiece *cs_pieces;
static unsigned cs_frame_count;
static unsigned cs_sprite_count;

/* Center wheel at x=0 (no 8px white gap) and keep sprites aligned inside 256x240. */
enum { CS_OFF_X = 8, CS_OFF_Y = 40 };

static COLD int charsel_load_bg(unsigned id, unsigned bat_addr, unsigned cg_addr, int set_pal)
{
    unsigned bytes = screens[id].bytes;
    if (bytes < 2048 || bytes > 0x54000 ||
        !load_bank(BINARY_LBA_SCREENS_BIN + screens[id].sector, level_start, level_start + bytes))
        return 0;
    unsigned w = read32(level_start), h = read32(level_start + 4);
    unsigned size = read32(level_start + 12);
    if (!w || !h || w > 64 || h > 64 || size > bytes - 544 - w * h * 2) return 0;
    const u16 *palette = (const u16 *)(level_start + 32);
    const u16 *map = palette + 256;
    const u16 *cg = map + w * h;
    if (set_pal) {
        for (int i = 1; i < 256; i++) menu_pal[i] = palette[i];
        menu_backdrop = palette[0];
    } else if (id == TM_CHARACTER_SELECT_BACKGROUND_0 || id == TM_CHARACTER_SELECT_BACKGROUND_1) {
        /* Copy palette bank 4 (64..79). */
        for (int i = 64; i < 80; i++) menu_pal[i] = palette[i];
    }
    upload(cg_addr, cg, size);
    int ox = 0;
    int oy = (h == 20) ? 5 : 0;
    for (int y = 0; y < 64; y++) {
        for (int x = 0; x < 64; x++) {
            unsigned tile;
            if (w == 30 && h == 20) {
                /* Extend top/bottom cleanly from row 0/19: black left (cols 0..5),
                 * transparent right (cols 6..29) so CS_BG0/CS_BG1 continue seamlessly. */
                int sx = x - ox;
                int sy = y - oy;
                if (sy >= 0 && sy < 20) {
                    tile = (sx >= 0 && sx < 30) ? map[sy * 30 + sx] : 0x0004u;
                } else {
                    tile = (sx >= 0 && sx < 6) ? 0x0000u : 0x0004u;
                }
            } else {
                tile = map[(y & (h - 1)) * w + (x & (w - 1))];
            }
            put(bat_addr + y * 64 + x, tile);
        }
    }
    return 1;
}

static void charsel_enter(int language)
{
    begin_screen_load();
    resident_act = -1; // Menu data replaces level_start and VDC1 patterns.
    audio_load_bank(SFX_MENU);
    resident_actors_sector = -1;
    /* Load the 3 character select KING planes:
     * BG1 = wheel (4bpp, pal 0), BG0 = stripes (4bpp, pal 4), BG3 = grid (4bpp, pal 4). */
    charsel_load_bg(TM_CHARACTER_SELECT_WHEEL, 0x00000, 0x02000, 1);
    charsel_load_bg(TM_CHARACTER_SELECT_BACKGROUND_0, 0x20000, 0x22000, 0);
    charsel_load_bg(TM_CHARACTER_SELECT_BACKGROUND_1, 0x21000, 0x2a000, 0);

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
    king_set_bg_mode(mode, mode, 0, mode);
    king_set_bg_prio(2, 4, 3, 1, 0);
    tetsu_set_priorities(6, 5, 2, 4, 3, 1, 7);
    king_set_scroll(KING_BG1, 0, 0);


    /* Load core character select patterns + active language banner into VDC1 (100% resident). */
    if (!load_bank(BINARY_LBA_CHARSEL_BIN, level_start, level_start + CHARSEL_BYTES)) {
        errors |= 0x1000;
        return;
    }
    const u16 *pal = (const u16 *)level_start;
    for (int i = 0; i < 256; i++) set_sprite_color(i, pal[i]);
    if (CHARSEL_DESC_BYTES > 16384) {
        errors |= 0x2000;
        return;
    }
    memcpy(screen_bank + 8192, level_start + CHARSEL_DESC_OFFSET, CHARSEL_DESC_BYTES);
    const u8 *desc = screen_bank + 8192;
    cs_frame_count = read32(desc);
    cs_frames = (const CharSelFrame *)(desc + 16);
    cs_pieces = (const CharSelPiece *)(cs_frames + cs_frame_count);

    vdc_set_vram_write(VDC1, 0);
    vdc_vram_stream(VDC1);
    const u16 *pats = (const u16 *)(level_start + CHARSEL_PAT_OFFSET);
    for (unsigned i = 0; i < CHARSEL_PAT_BYTES / 2; i++) vdc_vram_put(VDC1, pats[i]);

    /* Language mapping: 0=JP, 1=EN, 2=DE, 3=FR, 4=ES, 5=IT (clamp safely). */
    unsigned lang_idx = (language >= 1 && language <= 6) ? (unsigned)(language - 1) : 1u;
    if (lang_idx >= 6) lang_idx = 1u;
    vdc_set_vram_write(VDC1, CHARSEL_BANNER_SLOT * 64u);
    vdc_vram_stream(VDC1);
    const u16 *banner = (const u16 *)(level_start + CHARSEL_BANNER_OFFSET + lang_idx * CHARSEL_BANNER_STRIDE);
    for (unsigned i = 0; i < CHARSEL_BANNER_STRIDE / 2; i++) vdc_vram_put(VDC1, banner[i]);
    vdc_set_vram_write(VDC1, 0xff00);
    vdc_vram_stream(VDC1);
    for (int i = 0; i < 256; i++) vdc_vram_put(VDC1, 0);
    vdc_set_satb_address(VDC1, 0xff00);

    coursesel_active = 0;
    menu_active = 0;
    charsel_active = 1;
    start_game = 0;
}

void PcfxCharSelectEnter(int language)
{
    charsel_enter(language);
}

void PcfxCharSelectSprite(unsigned anim, unsigned key, int x, int y,
                          unsigned frameFlags, int ox, int oy, int w_dim, int h_dim, int has_dim)
{
    if (!cs_frames || !charsel_active) return;
    for (unsigned i = 0; i < cs_frame_count; i++) {
        const CharSelFrame *f = cs_frames + i;
        if (f->anim != anim || f->key != key) continue;
        unsigned fx = !!(frameFlags & (1u << 10));
        unsigned fy = !!(frameFlags & (1u << 11));
        /* TransformSprite already subtracted the pivot offset for ROT_SCALE_ENABLE sprites. */
        int rot_scale = !!(frameFlags & 0x20u);
        int ax = rot_scale ? 0 : (has_dim ? (fx ? (w_dim - ox) : ox) : (f->w / 2));
        int ay = rot_scale ? 0 : (has_dim ? (fy ? (h_dim - oy) : oy) : (f->h / 2));
        int base_x = x + CS_OFF_X - ax;
        int base_y = y + CS_OFF_Y - ay;
        /* Keep the right-aligned SELECT A CHARACTER banner (740,743-746,748; NOT 747 subtext!)
         * inside 256x240 and in the upper band so it never shares scanlines with Sonic's
         * head and the up arrow (avoids HuC6270 16-sprite-unit/line limit). */
        if (anim == 740 || (anim >= 743 && anim <= 746) || anim == 748) {
            int max_x = WIDTH - (int)f->w;
            if (base_x > max_x) base_x = max_x;
            base_y = 14;
        }
        /* Locked characters use palette slot 15 (dark silhouette). */
        unsigned pal = (frameFlags & 0x40000u) ? 15u : f->pal;
        for (unsigned j = 0; j < f->count && cs_sprite_count < 64; j++) {
            const CharSelPiece *p = cs_pieces + f->first + j;
            int pw = (p->cg & 1) ? 32 : 16;
            int ph = (p->cg & 2) ? 32 : 16;
            int px = fx ? (f->w - pw - p->x) : p->x;
            int py = fy ? (f->h - ph - p->y) : p->y;
            int sx = base_x + px;
            int sy = base_y + py;
            if (sx <= -pw || sx >= WIDTH || sy <= -ph || sy >= HEIGHT) continue;
            unsigned attr = pal | (fx << 11) | (fy << 15)
                          | 0x0080u
                          | ((p->cg & 1) ? 0x0100u : 0u)
                          | ((p->cg & 2) ? 0x1000u : 0u);
            vdc_vram_put(VDC1, (u16)(sy + 64));
            vdc_vram_put(VDC1, (u16)(sx + 32));
            vdc_vram_put(VDC1, (u16)(p->pat * 2));
            vdc_vram_put(VDC1, (u16)attr);
            cs_sprite_count++;
        }
        break;
    }
}

static void charsel_begin_frame(void)
{
    vdc_set_vram_write(VDC1, 0xff00);
    vdc_vram_stream(VDC1);
    cs_sprite_count = 0;
}

static void charsel_end_frame(void)
{
    while (cs_sprite_count++ < 64) for (int i = 0; i < 4; i++) vdc_vram_put(VDC1, 0);
    vdc_set_satb_address(VDC1, 0xff00);
    reveal_menu(menu_backdrop);
    vdc_setreg(VDC1, VDC_REG_CR, VDC_CR_SB);
    vdc_setreg(VDC1, VDC_REG_DCR, VDC_DCR_SATB_AUTO);
    int bg0y = 0, bg2x = 0, bg2y = 0;
    PcfxReadCharSelectScroll(&bg0y, &bg2x, &bg2y);
    king_set_scroll(KING_BG0, 0, bg0y & 511);
    king_set_scroll(KING_BG3, bg2x & 511, bg2y & 511);
}
