#pragma once
#include "../build/menus.h"
#ifndef BINARY_LBA_MENUS_BIN
#define BINARY_LBA_MENUS_BIN 0
#endif

typedef struct {
    u16 anim, variant, w, h, first, count;
    u8 pal, reserved;
} MenuFrame;

typedef struct {
    u16 pat;
    u8 x, y, cg, pad;
} MenuPiece;

static const MenuFrame *mn_frames;
static const MenuPiece *mn_pieces;
static unsigned mn_frame_count;
static unsigned mn_sprite_count;

static int menu_load_bg(unsigned id, unsigned bat_addr, unsigned cg_addr, int copy_pal, int pal_offset)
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
    if (copy_pal) {
        for (int i = pal_offset ? pal_offset : 1; i < 256; i++) menu_pal[i] = palette[i];
    }
    upload(cg_addr, cg, size);
    int ox = (w == 30) ? 1 : 0;
    int oy = (h == 20) ? 5 : 0;
    // The options' checks repeat every 6 rows. Their header must not.
    int checks = id == TM_OPTIONS_BG0 ? 12 : 0;
    for (int y = 0; y < 64; y++) {
        int sy = y - oy;
        if (checks && (sy < 0 || sy >= (int)h)) sy += sy < 0 ? checks : -checks;
        if (sy < 0) sy = 0;
        else if (sy >= (int)h) sy = (int)h - 1;
        for (int x = 0; x < 64; x++) {
            int sx = x - ox;
            if (sx < 0) sx = 0;
            else if (sx >= (int)w) sx = (int)w - 1;
            put(bat_addr + y * 64 + x, map[sy * w + sx]);
        }
    }
    return 1;
}

enum { WEDGE_BAT = 0x21000, WEDGE_CG = 0x2a000 };
static unsigned mn_wedge;

// Steps count down from fully colored to 0, the menu's resting picture.
void PcfxMenuWedge(unsigned step)
{
    if (step < MENU_WEDGE_STEPS) mn_wedge = step;
}

static void menu_wedge_commit(void)
{
    king_set_bat_cg_addr(KING_BG3, (WEDGE_BAT >> 10) + mn_wedge, WEDGE_CG >> 10);
}

void PcfxMenuEnter(unsigned id)
{
    if (id >= 3) return;
    begin_screen_load();
    resident_act = -1; // Menu data replaces level_start and VDC1 patterns.
    resident_actors_sector = -1;
    if (id == 2) {
        menu_load_bg(TM_OPTIONS_BG0, 0x20000, 0x22000, 1, 0);
        menu_load_bg(TM_OPTIONS_LANGUAGE_SELECT, 0x21000, 0x2a000, 0, 0);
        /* Options: crisp blue-teal backdrop matching SA2 menu tint. */
        menu_backdrop = 0x52b6u;
    } else {
        // White, with the GBA's green or amber wedge on BG3.
        menu_backdrop = MENU_WHITE;
        menu_pal[1] = id == 0 ? MENU_GREEN : MENU_ORANGE;
        king_set_bg_size(KING_BG3, KING_BGSIZE_256, KING_BGSIZE_256, 0, 0);
        PcfxMenuWedge(MENU_WEDGE_STEPS - 1);
        menu_wedge_commit();
    }

    static u16 mn_code[] = {
        KING_CODE_NOP, KING_CODE_NOP,
        KING_CODE_NOP, KING_CODE_NOP,
        KING_CODE_NOP, KING_CODE_NOP, KING_CODE_NOP, KING_CODE_NOP,
        KING_CODE_BG0_BATCG_0, KING_CODE_BG0_BATCG_1,
        KING_CODE_BG3_BATCG_0, KING_CODE_BG3_BATCG_1,
        KING_CODE_NOP, KING_CODE_NOP, KING_CODE_BG0_BAT_0, KING_CODE_BG3_BAT_0
    };
    king_write_microprogram(mn_code, 0, 16);
    int mode = KING_BGMODE_BAT | KING_BGMODE_16_PAL;
    king_set_bg_mode(id == 2 ? mode : 0, 0, 0, mode);
    king_set_bg_prio(2, 4, 3, 1, 0);
    tetsu_set_priorities(6, 5, 2, 4, 3, 1, 7);
    king_set_scroll(KING_BG0, 0, 0);
    king_set_scroll(KING_BG3, 0, 0);


    if (!load_bank(BINARY_LBA_MENUS_BIN + menu_banks[id].sector,
                   level_start, level_start + menu_banks[id].bytes)) {
        errors |= 0x10000;
        return;
    }
    if (menu_banks[id].wedge_bytes) {
        const u16 *maps = (const u16 *)(level_start + menu_banks[id].wedge);
        const unsigned bats = MENU_WEDGE_STEPS * 1024;
        _Static_assert(WEDGE_BAT + MENU_WEDGE_STEPS * 1024 <= WEDGE_CG, "wedge maps overlap their tiles");
        upload(WEDGE_BAT, maps, bats * 2);
        upload(WEDGE_CG, maps + bats, menu_banks[id].wedge_bytes - bats * 2);
    }
    const u16 *pal = (const u16 *)level_start;
    for (int i = 0; i < 256; i++) set_sprite_color(i, pal[i]);
    unsigned desc_bytes = menu_banks[id].desc_bytes;
    if (desc_bytes > 16384) { errors |= 0x20000; return; }
    memcpy(screen_bank + 8192, level_start + 512, desc_bytes);
    const u8 *desc = screen_bank + 8192;
    mn_frame_count = read32(desc);
    mn_frames = (const MenuFrame *)(desc + 16);
    mn_pieces = (const MenuPiece *)(mn_frames + mn_frame_count);

    vdc_set_vram_write(VDC1, 0);
    vdc_vram_stream(VDC1);
    const u16 *pats = (const u16 *)(level_start + 512 + desc_bytes);
    for (unsigned i = 0; i < menu_banks[id].pat_bytes / 2; i++) vdc_vram_put(VDC1, pats[i]);
    vdc_set_vram_write(VDC1, 0xff00);
    vdc_vram_stream(VDC1);
    for (int i = 0; i < 256; i++) vdc_vram_put(VDC1, 0);
    vdc_set_satb_address(VDC1, 0xff00);

    charsel_active = 0;
    coursesel_active = 0;
    menu_active = (int)(id + 1);
}

// The GBA highlights an item by giving it its neighbor's palette. Items are
// neighboring variants, so that is the palette of the next or last frame.
static int mn_borrow;
void PcfxMenuPalette(int step) { mn_borrow = step; }

void PcfxMenuSprite(unsigned anim, unsigned variant, int x, int y,
                    unsigned frameFlags, int ox, int oy, int w_dim, int h_dim, int has_dim)
{
    if (!mn_frames || !menu_active) return;
    for (unsigned i = 0; i < mn_frame_count; i++) {
        const MenuFrame *f = mn_frames + i;
        if (f->anim != anim || f->variant != variant) continue;
        unsigned fx = !!(frameFlags & (1u << 10));
        unsigned fy = !!(frameFlags & (1u << 11));
        int rot_scale = !!(frameFlags & 0x20u);
        int ax = rot_scale ? 0 : (has_dim ? (fx ? (w_dim - ox) : ox) : 0);
        int ay = rot_scale ? 0 : (has_dim ? (fy ? (h_dim - oy) : oy) : 0);
        int base_x = x + 8 - ax;
        int base_y = y + 40 - ay;
        for (unsigned j = 0; j < f->count && mn_sprite_count < 64; j++) {
            const MenuPiece *p = mn_pieces + f->first + j;
            int pw = (p->cg & 1) ? 32 : 16;
            int ph = (p->cg & 2) ? 32 : 16;
            int px = fx ? (f->w - pw - p->x) : p->x;
            int py = fy ? (f->h - ph - p->y) : p->y;
            int sx = base_x + px;
            int sy = base_y + py;
            if (sx <= -pw || sx >= WIDTH || sy <= -ph || sy >= HEIGHT) continue;
            unsigned attr = f[mn_borrow].pal | 0x0080u | (fx << 11) | (fy << 15)
                          | ((p->cg & 1) ? 0x0100u : 0u)
                          | ((p->cg & 2) ? 0x1000u : 0u);
            vdc_vram_put(VDC1, (u16)(sy + 64));
            vdc_vram_put(VDC1, (u16)(sx + 32));
            vdc_vram_put(VDC1, (u16)(p->pat * 2));
            vdc_vram_put(VDC1, (u16)attr);
            mn_sprite_count++;
        }
        break;
    }
}

static void menus_begin_frame(void)
{
    vdc_set_vram_write(VDC1, 0xff00);
    vdc_vram_stream(VDC1);
    mn_sprite_count = 0;
    mn_borrow = 0;
}

static void menus_end_frame(void)
{
    if (menu_active != 3) menu_wedge_commit();
    while (mn_sprite_count++ < 64) for (int i = 0; i < 4; i++) vdc_vram_put(VDC1, 0);
    vdc_set_satb_address(VDC1, 0xff00);
    reveal_menu(menu_backdrop);
    vdc_setreg(VDC1, VDC_REG_CR, VDC_CR_SB);
    vdc_setreg(VDC1, VDC_REG_DCR, VDC_DCR_SATB_AUTO);
}
