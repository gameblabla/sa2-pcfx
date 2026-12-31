#pragma once
#include "../build/menus.h"
#ifndef BINARY_LBA_MENUS_BIN
#define BINARY_LBA_MENUS_BIN 0
#endif

typedef struct {
    u16 anim, variant, w, h, first, count;
    u8 pal, layers; // bit 7 selects VDC0, low nibble selects the idle palette
} MenuFrame;

typedef struct {
    u16 pat;
    u8 x, y, cg, pad;
} MenuPiece;

static const MenuFrame *mn_frames;
static const MenuPiece *mn_pieces;
static unsigned mn_frame_count;
static unsigned mn_sprite_count;

static int menu_load_bg(unsigned id)
{
    if (id >= sizeof screens / sizeof screens[0]) return 0;
    unsigned bytes = screens[id].bytes;
    if (bytes < 2048 || bytes > 0x54000 ||
        !load_bank(BINARY_LBA_SCREENS_BIN + screens[id].sector, level_start, level_start + bytes))
        return 0;
    unsigned w = read32(level_start), h = read32(level_start + 4);
    unsigned size = read32(level_start + 12);
    if (!w || !h || w > 64 || h > 64 || 544 + w*h*2 > bytes || size > bytes - 544 - w*h*2) return 0;
    const u16 *palette = (const u16 *)(level_start + 32);
    const u16 *map = palette + 256;
    const u16 *cg = map + w * h;
    memcpy(menu_pal, palette, 512);
    upload(0x22000, cg, size);
    int ox = (w == 30) ? 1 : 0;
    int oy = (h == 20) ? 5 : 0;
    // The options' checks repeat every 6 rows. Their header must not.
    int checks = id == TM_OPTIONS_BG0 ? 12 : 0;
    for (int y = 0; y < 64; y++) {
        int sy = y - oy;
        if (id == TM_SOUND_TEST_BG) sy %= h;
        if (checks && (sy < 0 || sy >= (int)h)) sy += sy < 0 ? checks : -checks;
        if (sy < 0) sy = 0;
        else if (sy >= (int)h) sy = (int)h - 1;
        for (int x = 0; x < 64; x++) {
            int sx = x - ox;
            if (id == TM_SOUND_TEST_BG) sx %= w;
            // Continue the checks past the keyboard's rightmost buttons.
            if (id == TM_OPTIONS_ENTER_NAME && sy >= 13 && sy <= 18 && sx >= (int)w) sx %= w;
            if (sx < 0) sx = 0;
            else if (sx >= (int)w) sx = (int)w - 1;
            put(0x20000 + y * 64 + x, map[sy * w + sx]);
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

static unsigned mn_page, mn_name_row;

void PcfxNamePage(unsigned row)
{
    if (row == mn_name_row || row > 15) return;
    mn_name_row = row;
    const u16 *grid = (const u16 *)(screen_bank + 544) + row * 44;
    for (unsigned y = 0; y < 14; y++) {
        king_set_kram_write(0x21000 + y * 64, 1);
        for (unsigned x = 0; x < 22; x++) king_kram_write(*grid++);
    }
}

// Tile zero can hold visible art. Reserve an empty pattern outside each map.
static void clear_menu_layer(unsigned bat, unsigned cg)
{
    for (int i = 0; i < 16; i++) put(cg + 1023 * 16 + i, 0);
    king_set_kram_write(bat, 1);
    for (int i = 0; i < 4096; i++) king_kram_write(1023);
}

enum { MENU_LOBBY = 4 };

// The black box of choices on BG0, over the green carets on BG3.
static COLD int lobby_backdrop(void)
{
    static const unsigned short ids[2] = { TM_MESSAGE_BOX_BLACK, TM_GREEN_CARET };
    mn_wedge = 0;
    for (int layer = 0; layer < 2; layer++) {
        if (!load_screen(ids[layer])) return 0;
        unsigned w = read32(screen_bank), h = read32(screen_bank + 4);
        const u16 *palette = (const u16 *)(screen_bank + 32);
        const u16 *map = palette + 256;
        unsigned bat = layer ? WEDGE_BAT : 0x20000, cg = layer ? WEDGE_CG : 0x22000;
        upload(cg, map + w * h, read32(screen_bank + 12));
        if (!layer) clear_menu_layer(bat, cg);
        for (unsigned y = 0; y < 32; y++)
            for (unsigned x = 0; x < 32; x++) {
                // The GBA picture starts 8 dots right and 40 lines down.
                unsigned sx = layer ? (x + w - 1) % w : x - 2;
                unsigned sy = layer ? (y + h - 5) % h : y - 5;
                if (sx >= w || sy >= h) continue;
                u16 entry = map[sy * w + sx];
                if (entry & 0x0fff || layer)
                    memcpy(menu_pal + (entry >> 12) * 16, palette + (entry >> 12) * 16, 32);
                put(bat + y * 32 + x, entry);
            }
    }
    king_set_bg_size(KING_BG0, KING_BGSIZE_256, KING_BGSIZE_256, 0, 0);
    king_set_bat_cg_addr(KING_BG0, 0x20000 >> 10, 0x22000 >> 10);
    king_set_bg_size(KING_BG3, KING_BGSIZE_256, KING_BGSIZE_256, 0, 0);
    return 1;
}

COLD void PcfxMenuEnter(unsigned id)
{
    if (id >= sizeof menu_banks / sizeof menu_banks[0]) return;
    begin_screen_load();
    resident_act = -1; // Menu data replaces level_start and VDC1 patterns.
    resident_actors_sector = -1;
    int lobby = id >= LOBBY_BANK;
    int options = id >= 2 && !lobby;
    int keyboard = options && mn_page == TM_OPTIONS_ENTER_NAME;
    int records = options && mn_page == TM_TILEMAP_139;
    if (options) {
        if (!menu_load_bg(mn_page)) errors |= 0x10000;
        if (keyboard) {
            if (!load_screen(TM_OPTIONS_ENTER_NAME_CHARACTERS)) { errors |= 0x10000; return; }
            const u16 *grid = (const u16 *)(screen_bank + 544);
            upload(0x2a000, grid + 22*44, read32(screen_bank + 12));
            memcpy(menu_pal + 208, screen_bank + 32 + 208*2, 32);
            clear_menu_layer(0x21000, 0x2a000);
            mn_name_row = ~0u;
        }
        menu_backdrop = records ? menu_pal[255] : 0x52b6u;
        if (mn_page == TM_OPTIONS_LANGUAGE_SELECT) menu_backdrop = menu_pal[14 * 16 + 7];
        if (records) {
            clear_menu_layer(0x20000, 0x22000);
            clear_menu_layer(0x21000, 0x2a000);
        }
    } else if (lobby) {
        menu_backdrop = 0x0088;
        if (!lobby_backdrop()) { errors |= 0x10000; return; }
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
    king_set_bg_mode(options || lobby ? mode : 0, 0, 0, !options || keyboard || records ? mode : 0);
    king_set_bg_prio(2, 4, 3, 1, 0);
    tetsu_set_priorities(6, 5, 2, 4, 3, 1, 7);
    king_set_scroll(KING_BG0, 0, 0);
    king_set_scroll(KING_BG3, keyboard ? 480 : 0, keyboard ? 433 : 0);
    if (keyboard || records) {
        king_set_bg_prio(1, 4, 3, 2, 0);
        tetsu_set_priorities(6, 5, 1, 4, 3, 2, 7);
    }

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
    if (desc_bytes > sizeof screen_bank - 8192) { errors |= 0x20000; return; }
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

    if (options) {
        // Keep shared gameplay patterns at the beginning of VDC0.
        const unsigned base = (VDC0_PLAYER + 1) & ~1u;
        if (base + menu_banks[id].pat_bytes / 128 > 1020) { errors |= 0x20000; return; }
        loaded_character = -1; // The next act reloads the runner's patterns.
        vdc_set_vram_write(VDC0, base * 64);
        vdc_vram_stream(VDC0);
        for (unsigned i = 0; i < menu_banks[id].pat_bytes / 2; i++) vdc_vram_put(VDC0, pats[i]);
    }
    charsel_active = 0;
    coursesel_active = 0;
    menu_active = options ? 3 : lobby ? MENU_LOBBY : (int)(id + 1);
}

COLD void PcfxLobbyEnter(unsigned character)
{
    PcfxMenuEnter(LOBBY_BANK + character);
}

void PcfxOptionsPage(unsigned background, unsigned language)
{
    mn_page = background;
    unsigned bank = background == TM_SOUND_TEST_BG ? 9
        : background == TM_TILEMAP_139 || background == TM_OPTIONS_TIME_RECORD_BG0 ? 8
        : 2 + (language < 6 ? language : 1);
    PcfxMenuEnter(bank);
}

// Two 10x20 maps slide in independently on the records screen.
// The tenth column is padding.
void PcfxRecordLayer(unsigned id, unsigned layer)
{
    if (mn_page != TM_TILEMAP_139 || layer < 1 || layer > 2) return;
    if (id >= sizeof screens / sizeof screens[0] || screens[id].bytes > 8192 || !load_screen(id) || read32(screen_bank) != 10 || read32(screen_bank+4) != 20) {
        errors |= 0x10000;
        return;
    }
    const u16 *palette = (const u16 *)(screen_bank + 32);
    const u16 *map = palette + 256;
    unsigned first = (map[0] >> 12) * 16;
    memcpy(menu_pal + first, palette + first, 32);
    upload(layer == 1 ? 0x22000 : 0x2a000, map + 200, read32(screen_bank + 12));
    for (unsigned y = 0; y < 20; y++) {
        king_set_kram_write((layer == 1 ? 0x20000 : 0x21000) + (y + 5) * 64 + 32, 1);
        for (unsigned x = 0; x < 9; x++) king_kram_write(map[y*10+x]);
    }
    if (!menu_pending) {
        for (unsigned i = first; i < first + 16; i++) tetsu_set_palette(i, menu_pal[i]);
    }
}

void PcfxRecordScroll(int bg, int portrait)
{
    // Place the art at (256, 40) so BG0 never crosses into its extended area.
    king_set_scroll(KING_BG0, (bg + 248) & 511, 0);
    king_set_scroll(KING_BG3, (portrait + 248) & 511, 16);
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
        if (anim == 969) { base_x -= 8; base_y -= 40; }
        int back = f->layers & 128;
        // Leave a full 16 lines between wide rows on the VDC.
        if (menu_active == 3 && mn_page == TM_OPTIONS_BG0 && (frameFlags & 0x3000) == 0x3000 && y >= 30)
            base_y += (y - 30) / 15;
        if (anim == 953 && variant < 6) base_y += variant;
        if (anim == 957 && variant == 5 && mn_page == TM_OPTIONS_LANGUAGE_SELECT) base_y += (y - 40) / 15;
        for (unsigned j = 0; j < f->count && mn_sprite_count < 64; j++) {
            const MenuPiece *p = mn_pieces + f->first + j;
            int pw = (p->cg & 1) ? 32 : 16;
            int ph = (p->cg & 2) ? 32 : 16;
            int px = fx ? (f->w - pw - p->x) : p->x;
            int py = fy ? (f->h - ph - p->y) : p->y;
            int sx = base_x + px;
            int sy = base_y + py;
            if (sx <= -pw || sx >= WIDTH || sy <= -ph || sy >= HEIGHT) continue;
            // The lobby's second palette dims a choice; the others borrow one.
            unsigned pal = menu_active != MENU_LOBBY ? f[mn_borrow].pal : mn_borrow ? 15 : f->pal;
            unsigned attr = pal | 0x0080u | (fx << 11) | (fy << 15)
                          | ((p->cg & 1) ? 0x0100u : 0u)
                          | ((p->cg & 2) ? 0x1000u : 0u);
            if (menu_active == 3) {
                if ((frameFlags >> 16) == 1 && (f->layers & 15))
                    attr = (attr & ~15u) | (f->layers & 15);
                unsigned pat = p->pat + (back ? ((VDC0_PLAYER + 1) & ~1u) : 0);
                sprite_queue(back ? VDC0 : VDC1, sx, sy, pat, attr);
                continue;
            }
            vdc_vram_put(VDC1, (u16)(sy + 64));
            vdc_vram_put(VDC1, (u16)(sx + 32));
            vdc_vram_put(VDC1, (u16)(p->pat * 2));
            vdc_vram_put(VDC1, (u16)attr);
            mn_sprite_count++;
        }
        break;
    }
}

void PcfxSpeaker(unsigned frame, int x, int y, int scrollX, int scrollY)
{
    int radius = 40 + frame * 4;
    king_set_scroll(KING_BG0, scrollX & 255, scrollY & 255);
    PcfxMenuSprite(974, frame, x, y, 0, radius, radius, radius * 2, radius * 2, 1);
}

static void menus_begin_frame(void)
{
    vdc_set_vram_write(VDC1, 0xff00);
    vdc_vram_stream(VDC1);
    if (menu_active == 3) sprite_begin();
    mn_sprite_count = 0;
    mn_borrow = 0;
}

static void menus_end_frame(void)
{
    if (menu_active == 3) {
        sprite_commit_sat(VDC0);
        sprite_commit_sat(VDC1);
        reveal_menu(menu_backdrop);
        return;
    }
    menu_wedge_commit();
    while (mn_sprite_count++ < 64) for (int i = 0; i < 4; i++) vdc_vram_put(VDC1, 0);
    vdc_set_satb_address(VDC1, 0xff00);
    reveal_menu(menu_backdrop);
    vdc_setreg(VDC1, VDC_REG_CR, VDC_CR_SB);
    vdc_setreg(VDC1, VDC_REG_DCR, VDC_DCR_SATB_AUTO);
}
