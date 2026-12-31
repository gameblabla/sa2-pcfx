#pragma once
#include "../../../include/platform/pcfx/special.h"

// The world task writes the native rows. The final 50 KiB of the act window
// holds the 1024-square floor as an indexed map and KING byte-ordered
// characters, then the sky for VDC0's background, all from tools/scenes.py.
// KING shows the floor and nothing else: on a console a change of its mode or
// addresses at the horizon spoils a line.
enum { FLOOR_OFFSET = 0x47800, FLOOR_TOP = SPECIAL_FLOOR_TOP, FLOOR_END = SPECIAL_FLOOR_END };
enum { SKY_MAP = 32 * 32, SKY_TILE = VDC0_PLAYER * 4 };
_Static_assert((SPECIAL_SKY_TILES + 3) / 4 == SPECIAL_SKY_PATTERNS, "room for the sky on VDC0");
_Static_assert(SKY_TILE * 16 >= SKY_MAP, "sky map and characters");

// player_dir is free until the next act reloads the player.
typedef struct { SpecialFloorRow row[FLOOR_END - FLOOR_TOP]; int sky; } FloorFrame;
_Static_assert(2*sizeof(FloorFrame) <= sizeof player_dir, "special frames");
static FloorFrame *const floor_frames = (FloorFrame *)player_dir;
static volatile unsigned floor_shown;
static int special_ready;

// Read by floor.S.
typedef struct {
    unsigned saved[3];
    unsigned rows, end;
} FloorLine;
#define floor_line (*(volatile FloorLine *)0x7BC0)
extern void floor_line_irq(void);

// The sky's lines replace some of the floor's. Already merged on disc.
static void special_palette(void)
{
    memcpy(scene_pal, level_start + FLOOR_OFFSET, 512);
    screen_fade_shown = ~0u;
}

static COLD void special_sky(const u16 *map, unsigned tiles)
{
    vdc_setreg(VDC0, VDC_REG_MWR, 0);
    vdc_set_vram_write(VDC0, 0);
    vdc_vram_stream(VDC0);
    // Tile 0 is empty and lets the floor show.
    for (unsigned i = 0; i < SKY_MAP; i++)
        vdc_vram_put(VDC0, SKY_TILE + (i < SPECIAL_SKY_ROWS * 32 ? map[i] : 0));
    map += SPECIAL_SKY_ROWS * 32;
    vdc_set_vram_write(VDC0, SKY_TILE * 16);
    vdc_vram_stream(VDC0);
    for (unsigned i = 0; i < tiles * 16; i++) vdc_vram_put(VDC0, map[i]);
}

COLD void PcfxSpecialStageEnter(unsigned character, unsigned zone)
{
    if (zone >= 7 || character >= 5) { errors |= 0x8000; return; }
    PcfxSceneEnter(SCENE_SPECIAL + character);
    if (!scene_active) return;
    // The scene bank has to stay resident below the floor.
    if (scenes[SCENE_SPECIAL + character].bytes > FLOOR_OFFSET) { errors |= 0x8000; return; }
    special_active = 1;
    special_ready = 0;
    unsigned bytes = special_zones[zone].bytes, chars = special_zones[zone].chars;
    u8 *floor = level_start + FLOOR_OFFSET;
    if (bytes > 0x54000 - FLOOR_OFFSET
        || !load_bank(BINARY_LBA_SCENES_BIN + special_zones[zone].sector, floor, floor + bytes)) {
        errors |= 0x8000;
        return;
    }
    special_palette();
    upload(0x28000, (const u16 *)(floor + 512), 32768);
    upload(0x2000, (const u16 *)(floor + 512 + 32768), chars);
    special_sky((const u16 *)(floor + 512 + 32768 + chars), special_zones[zone].tiles);
    // KRAM has the floor. Only its palette stays.
    audio_jingle_load(floor + 2048, 1);
    // The sprites' patterns are in RAM, so their KRAM is free.
    static const u8 songs[] = { 52, 54, 0 };
    AudioSpace kram = { KRAM_VDC1_OVERFLOW_ADDR, KRAM_VDC1_OVERFLOW_ADDR + KRAM_VDC1_OVERFLOW_WORDS };
    audio_load_ready(songs, &kram, 1, floor + 2048 + AUDIO_SPECIAL_BYTES, level_start + 0x54000);
    special_ready = 1;
}

// The matrix latches at HSYNC. A line's interrupt writes the next one.
enum { FIRST_ROW = RASTER_TOP + FLOOR_TOP - 1,
       LAST_ROW = RASTER_TOP + FLOOR_END - 1 };
_Static_assert(FIRST_ROW == 121, "FLOOR_FIRST in floor.S");
enum { LINE_TICKS = 91 }; // 1365 clocks, one scanline

// Vertical blank: aim the line interrupt at the shown frame.
static void special_show(void)
{
    const FloorFrame *frame = floor_frames + floor_shown;
    vdc_setreg(VDC0, VDC_REG_BXR, (frame->sky + (240 - WIDTH) / 2) & 255);
    floor_line.rows = (unsigned)frame->row;
    floor_line.end = (LAST_ROW - FIRST_ROW) * sizeof *frame->row;
}

static inline void timer_reg(unsigned control, unsigned period)
{
    __asm__ volatile ("out.h %0, 0xF80[r0]\n\tout.h %1, 0xF00[r0]" : : "r"(period), "r"(control) : "memory");
}

// The line before the horizon. floor.S takes the remaining ones.
static void special_irq(void)
{
    unsigned select;
    __asm__ volatile ("in.h 0x600[r0], %0" : "=r"(select));
    if (select & 0x800u) {
        int line = raster_line();
        if (line >= FIRST_ROW && line < LAST_ROW - 1) {
            const SpecialFloorRow *r = floor_frames[floor_shown].row + line - FIRST_ROW;
            gfx_king_reg_(0x38, (u16)r->a);
            gfx_king_reg_(0x39, (u16)r->b);
            gfx_king_reg_(0x3a, (u16)r->c);
            gfx_king_reg_(0x3b, (u16)r->d);
            // Start on a line's edge, so every later interrupt comes mid-line.
            while (raster_line() == line) {}
            timer_reg(2, LINE_TICKS / 2);
            timer_reg(3, LINE_TICKS);
        }
    } else {
        unsigned status;
        __asm__ volatile ("out.h %1, 0x600[r0]\n\tin.h 0x604[r0], %0" : "=r"(status) : "r"(0x53));
        (void)status;
    }
    __asm__ volatile ("out.h %0, 0x600[r0]" : : "r"(select & 127) : "memory");
}

static void special_start(void)
{
    u16 code[16];
    for (unsigned i = 0; i < 8; i++) {
        code[i] = KING_CODE(i, 1, 1, 0, 0);
        code[8+i] = KING_CODE(i, 2, 1, 0, 0);
    }
    king_disable_microprogram();
    king_write_microprogram(code, 0, 16);
    king_set_bg_size(KING_BG0, KING_BGSIZE_1024, KING_BGSIZE_1024, 0, 0);
    king_set_bg_prio(1, 2, 3, 4, 1);
    tetsu_set_priorities(6,5,2,3,4,1,7);
    tetsu_set_king_palette(0,0,0,0);
    tetsu_set_vdc_palette(0,256);
    king_set_bat_cg_addr(KING_BG0, 0x28000 >> 10, 0x2000 >> 10);
    king_set_bg_mode(KING_BGMODE_BAT | KING_BGMODE_256_PAL, 0, 0, 0);
    gfx_king_reg_(0x30, 0);
    gfx_king_reg_(0x31, (u16)-SPECIAL_FLOOR_PIVOT & 0x7ff);
    gfx_king_reg_(0x3c, 0);
    gfx_king_reg_(0x3d, 0);
    vdc_setreg(VDC0, VDC_REG_BYR, 0);
    vdc_layers[VDC0] = VDC_CR_SB | VDC_CR_BB;
    vdc_setreg(VDC0, VDC_REG_CR, vdc_layers[VDC0]);
    special_show();
    king_enable_microprogram();
    irq_set_handler(0xD, special_irq);
    irq_set_raw_handler(0x9, floor_line_irq);
    irq_set_mask(0xBB); // KING and the timer
    irq_set_level(8);
    gfx_king_reg_(0x44, FIRST_ROW);
    gfx_king_reg_(0x40, 2);
    irq_enable();
}

static void special_stop(void)
{
    if (!special_running) return;
    irq_disable();
    timer_reg(0, 0);
    irq_set_mask(0xFB);
    gfx_king_reg_(0x40, 0);
    special_running = special_pending = 0;
    vdc_layers[VDC0] = VDC_CR_SB;
    vdc_setreg(VDC0, VDC_REG_CR, vdc_layers[VDC0]);
    tetsu_set_vdc_palette(256,256);
    king_disable_microprogram();
    king_set_bg_prio(4,3,2,1,0);
    king_set_bg_size(KING_BG0, KING_BGSIZE_512, KING_BGSIZE_512, 0, 0);
    king_set_bat_cg_addr(KING_BG0, 0x20000 >> 10, 0x22000 >> 10);
    king_set_scroll(KING_BG0, 0, 0);
    tetsu_set_priorities(5,4,6,3,2,1,7);
    tetsu_set_king_palette(SCENE_BLACK - SCENE_BLACK_INDEX,0,0,0);
    scene_mode = -1;
}

static void special_commit(void)
{
    if (special_pending) {
        floor_shown ^= 1;
        special_pending = 0;
    }
    if (!special_running) {
        special_start();
        special_running = 1;
    } else {
        special_show();
    }
}

// The rows of the next frame, or 0 while the floor is unavailable.
SpecialFloorRow *PcfxSpecialRows(unsigned angle)
{
    if (!special_ready || !special_active) return 0;
    FloorFrame *frame = floor_frames + (floor_shown ^ 1);
    frame->sky = -(int)angle;
    special_pending = 1;
    return frame->row;
}

void PcfxSpecialStageExit(void)
{
    special_stop();
    if (special_active) {
        audio_jingle_end();
        audio_forget_ready();
        audio_special = 0;
        // The sky's map took the place of the first shared patterns.
        vdc_set_vram_write(VDC0, 0);
        vdc_vram_stream(VDC0);
        for (unsigned i = 0; i < SKY_MAP; i++) vdc_vram_put(VDC0, actor_tiles[i]);
    }
    special_active = special_ready = special_pending = 0;
}
