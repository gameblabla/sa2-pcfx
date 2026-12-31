#pragma once
#include "../build/coursesel.h"
#ifndef BINARY_LBA_COURSESEL_BIN
#define BINARY_LBA_COURSESEL_BIN 0
#endif

extern void PcfxReadCourseSelectScroll(int *bg0x, int *bg0y);

typedef struct {
    unsigned key; // Tile index of the frame on the GBA
    u16 anim, w, h, first, count;
    u8 pal, reserved;
} CourseSelFrame;

typedef struct {
    u16 pat;
    u8 x, y, cg, pad;
} CourseSelPiece;

static const CourseSelFrame *crs_frames;
static const CourseSelPiece *crs_pieces;
static unsigned crs_frame_count;
static unsigned crs_sprite_count;
// The GBA draws by OBJ priority, then by oamFlags order, then by submission.
// The SAT only knows the last, so the frame is sorted before it goes out.
static u16 crs_sat[64][4];
static u8 crs_depth[64];

/* Center 160px world map vertically in 240px PC-FX canvas. */
enum { CRS_OFF_Y = 40 };

static int coursesel_load_bg(unsigned id, unsigned bat_addr, unsigned cg_addr, int copy_pal, int is_header)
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
        for (int i = 1; i < 176; i++) menu_pal[i] = palette[i];
        menu_backdrop = palette[0];
    } else if (is_header) {
        /* Copy header palette banks 11..15 (176..255). */
        for (int i = 176; i < 256; i++) menu_pal[i] = palette[i];
    }
    upload(cg_addr, cg, size);
    int ox = (w == 30) ? 1 : 0;
    int oy = (h == 20) ? 5 : 0;
    unsigned ocean_tile = map[(h - 1) * w + w / 2];
    for (int y = 0; y < 64; y++) {
        int sy = y - oy;
        for (int x = 0; x < 64; x++) {
            int sx = x - ox;
            if (sx < 0) sx = 0;
            else if (sx >= (int)w) sx = (int)w - 1;
            unsigned tile;
            if (is_header) {
                if (sy < 0) sy = 0;
                else if (sy >= (int)h) sy = (int)h - 1;
                tile = map[sy * w + sx];
            } else {
                /* Extend the world map beyond its 160px GBA height using pure ocean tiles
                 * instead of repeating row 19 (which smears the bottom of Music Plant). */
                if (sy < 0 || sy >= (int)h) tile = ocean_tile;
                else tile = map[sy * w + sx];
            }
            put(bat_addr + y * 64 + x, tile);
        }
    }
    return 1;
}

static void coursesel_enter(int character)
{
    begin_screen_load();
    resident_act = -1; // Menu data replaces level_start and VDC1 patterns.
    resident_actors_sector = -1;
    unsigned hdr = TM_STAGE_SELECT_BG_SONIC + (unsigned)(character < 5 ? character : 0);
    coursesel_load_bg(TM_STAGE_SELECT_MAP, 0x21000, 0x2a000, 1, 0);
    coursesel_load_bg(hdr, 0x00000, 0x02000, 0, 1);

    static u16 crs_code[] = {
        KING_CODE_BG1_BATCG_0, KING_CODE_BG1_BATCG_1,
        KING_CODE_NOP, KING_CODE_NOP,
        KING_CODE_NOP, KING_CODE_NOP, KING_CODE_BG1_BAT_0, KING_CODE_NOP,
        KING_CODE_BG3_BATCG_0, KING_CODE_BG3_BATCG_1,
        KING_CODE_NOP, KING_CODE_NOP,
        KING_CODE_NOP, KING_CODE_NOP, KING_CODE_BG3_BAT_0, KING_CODE_NOP
    };
    king_write_microprogram(crs_code, 0, 16);
    int mode = KING_BGMODE_BAT | KING_BGMODE_16_PAL;
    king_set_bg_mode(0, mode, 0, mode);
    king_set_bg_prio(2, 4, 3, 1, 0);
    tetsu_set_priorities(6, 5, 2, 4, 3, 1, 7);
    king_set_scroll(KING_BG1, 0, 0);
    king_set_scroll(KING_BG3, 0, 0);


    if (!load_bank(BINARY_LBA_COURSESEL_BIN, level_start, level_start + COURSESEL_BYTES)) {
        errors |= 0x4000;
        return;
    }
    const u16 *pal = (const u16 *)level_start;
    for (int i = 0; i < 256; i++) set_sprite_color(i, pal[i]);
    const u16 *title = pal + 256 + (character < 5 ? character : 0) * 16;
    for (int i = 0; i < 16; i++) set_sprite_color(COURSESEL_TITLE_BANK * 16 + i, title[i]);
    if (COURSESEL_DESC_BYTES > 16384) {
        errors |= 0x8000;
        return;
    }
    memcpy(screen_bank + 8192, level_start + COURSESEL_DESC_OFFSET, COURSESEL_DESC_BYTES);
    const u8 *desc = screen_bank + 8192;
    crs_frame_count = read32(desc);
    crs_frames = (const CourseSelFrame *)(desc + 16);
    crs_pieces = (const CourseSelPiece *)(crs_frames + crs_frame_count);

    vdc_set_vram_write(VDC1, 0);
    vdc_vram_stream(VDC1);
    const u16 *pats = (const u16 *)(level_start + COURSESEL_PAT_OFFSET);
    for (unsigned i = 0; i < COURSESEL_PAT_BYTES / 2; i++) vdc_vram_put(VDC1, pats[i]);
    /* Clear previous screen's SATB entries so Character Select never flashes during transition. */
    vdc_set_vram_write(VDC1, 0xff00);
    vdc_vram_stream(VDC1);
    for (int i = 0; i < 256; i++) vdc_vram_put(VDC1, 0);
    vdc_set_satb_address(VDC1, 0xff00);

    charsel_active = 0;
    menu_active = 0;
    coursesel_active = 1;
    start_game = 0;
}

COLD void PcfxCourseSelectEnter(int character)
{
    coursesel_enter(character);
}

void PcfxCourseSelectSprite(unsigned anim, unsigned key, int x, int y,
                            unsigned frameFlags, unsigned oamFlags, int ox, int oy, int w_dim, int h_dim, int has_dim)
{
    if (!crs_frames || !coursesel_active) return;
    for (unsigned i = 0; i < crs_frame_count; i++) {
        const CourseSelFrame *f = crs_frames + i;
        if (f->anim != anim || f->key != key) continue;
        unsigned fx = !!(frameFlags & (1u << 10));
        unsigned fy = !!(frameFlags & (1u << 11));
        int ax = has_dim ? (fx ? (w_dim - ox) : ox) : 0;
        int ay = has_dim ? (fy ? (h_dim - oy) : oy) : 0;
        int off_y = ((anim >= 749 && anim <= 756) || anim == 759) ? CRS_OFF_Y : 0;
        int base_x = x - ax;
        int base_y = y + off_y - ay;
        for (unsigned j = 0; j < f->count && crs_sprite_count < 64; j++) {
            const CourseSelPiece *p = crs_pieces + f->first + j;
            int pw = (p->cg & 1) ? 32 : 16;
            int ph = (p->cg & 2) ? 32 : 16;
            int px = fx ? (f->w - pw - p->x) : p->x;
            int py = fy ? (f->h - ph - p->y) : p->y;
            int sx = base_x + px;
            int sy = base_y + py;
            if (sx <= -pw || sx >= WIDTH || sy <= -ph || sy >= HEIGHT) continue;
            unsigned attr = f->pal | 0x0080u | (fx << 11) | (fy << 15)
                          | ((p->cg & 1) ? 0x0100u : 0u)
                          | ((p->cg & 2) ? 0x1000u : 0u);
            u16 *entry = crs_sat[crs_sprite_count];
            entry[0] = (u16)(sy + 64);
            entry[1] = (u16)(sx + 32);
            entry[2] = (u16)(p->pat * 2);
            entry[3] = (u16)attr;
            crs_depth[crs_sprite_count++] = (u8)(((frameFlags >> 12) & 3) << 5 | ((oamFlags >> 6) & 31));
        }
        break;
    }
}

static void coursesel_begin_frame(void)
{
    crs_sprite_count = 0;
}

static void coursesel_end_frame(void)
{
    vdc_set_vram_write(VDC1, 0xff00);
    vdc_vram_stream(VDC1);
    // The first SAT entry is in front.
    for (unsigned depth = 0, left = crs_sprite_count; left; depth++)
        for (unsigned i = 0; i < crs_sprite_count; i++) {
            if (crs_depth[i] != depth) continue;
            for (int j = 0; j < 4; j++) vdc_vram_put(VDC1, crs_sat[i][j]);
            left--;
        }
    for (unsigned i = crs_sprite_count; i < 64; i++)
        for (int j = 0; j < 4; j++) vdc_vram_put(VDC1, 0);
    vdc_set_satb_address(VDC1, 0xff00);
    reveal_menu(menu_backdrop);
    vdc_setreg(VDC1, VDC_REG_CR, VDC_CR_SB);
    vdc_setreg(VDC1, VDC_REG_DCR, VDC_DCR_SATB_AUTO);
    int bg0x = 0, bg0y = 0;
    PcfxReadCourseSelectScroll(&bg0x, &bg0y);
    king_set_scroll(KING_BG3, bg0x & 511, bg0y & 511);
}
