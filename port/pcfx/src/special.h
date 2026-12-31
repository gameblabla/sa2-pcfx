#pragma once
#include "../../../include/platform/pcfx/special.h"

// The world task writes the native rows. Both maps stay resident. The final
// 48 KiB of the act window holds the 1024-square floor as an indexed map and
// KING byte-ordered characters.
enum { FLOOR_OFFSET = 0x48000, FLOOR_TOP = SPECIAL_FLOOR_TOP, FLOOR_END = SPECIAL_FLOOR_END };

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
    const unsigned *sky;
} FloorLine;
#define floor_line (*(volatile FloorLine *)0x7BC0)
extern void floor_line_irq(void);
static unsigned floor_sky[24];

COLD void PcfxSpecialStageEnter(unsigned character, unsigned zone)
{
    if (zone >= 7 || character >= 5) { errors |= 0x8000; return; }
    PcfxSceneEnter(SCENE_SPECIAL + character);
    if (!scene_active) return;
    // The scene bank has to stay resident below the floor.
    if (scenes[SCENE_SPECIAL + character].bytes > FLOOR_OFFSET) { errors |= 0x8000; return; }
    special_active = 1;
    special_ready = 0;
    unsigned id = TM_SPECIAL_STAGE_1 + zone * 2;
    unsigned bytes = screens[id].bytes;
    u8 *floor = level_start + FLOOR_OFFSET;
    if (bytes > 0x54000 - FLOOR_OFFSET || bytes < 544 + 32768
        || !load_bank(BINARY_LBA_SCREENS_BIN + screens[id].sector, floor, floor + bytes)
        || read32(floor) != 128 || read32(floor+4) != 128 || read32(floor+8) != 8
        || read32(floor+12) > bytes - 544 - 32768) {
        errors |= 0x8000;
        return;
    }
    memcpy(scene_pal, floor + 32, 512);
    scene_pal[0] = 0x0088;
    upload(0x28000, (const u16 *)(floor + 544), 32768);
    upload(0x2000, (const u16 *)(floor + 544 + 32768), read32(floor+12));
    special_ready = 1;
}

// Both halves of KING's program are occupied by the rotated BG0 fetches.
// Switch from the sky to the floor at the horizon, then back to the sky
// on the last line. Scroll and matrix writes latch at HSYNC.
enum { FIRST_ROW = RASTER_TOP + FLOOR_TOP - 1,
       LAST_ROW = RASTER_TOP + FLOOR_END - 1 };
_Static_assert(FIRST_ROW == 121, "FLOOR_FIRST in floor.S");
enum { LINE_TICKS = 91 }; // 1365 clocks, one scanline
enum { HBLANK_WAIT = 150 }; // Four clocks each

// Vertical blank: aim the line interrupt at the shown frame.
static void special_show(void)
{
    const FloorFrame *frame = floor_frames + floor_shown;
    const unsigned list[] = {
        0x38 | 256 << 16, 0x3b | 256 << 16,
        0x30 | ((frame->sky + (240 - WIDTH) / 2) & 255) << 16, 0x31,
        // floor.S starts in the middle of the floor's last line. The writes
        // above wait for HSYNC by themselves. Those below act at once, and
        // the repeats hold them back until the line has been drawn.
        0x3a, 0x3a, 0x3a, 0x3a, 0x3a, 0x3a, 0x3a, 0x3a, 0x3a, 0x3a,
        0x20 | (0x24000 >> 10) << 16, 0x21 | (0x6000 >> 10) << 16,
        0x10 | (KING_BGMODE_BAT | KING_BGMODE_16_PAL) << 16
    };
    for (unsigned i = 0; i < sizeof list / sizeof *list; i++) {
        floor_sky[i] = list[i];
        gfx_king_reg_(list[i] & 0xffff, list[i] >> 16);
    }
    floor_line.rows = (unsigned)frame->row;
    floor_line.end = (LAST_ROW - FIRST_ROW) * sizeof *frame->row;
    floor_line.sky = floor_sky;
}

static inline void timer_reg(unsigned control, unsigned period)
{
    __asm__ volatile ("out.h %0, 0xF80[r0]\n\tout.h %1, 0xF00[r0]" : : "r"(period), "r"(control) : "memory");
}

// The horizon. floor.S takes the remaining lines.
static void special_irq(void)
{
    unsigned select;
    __asm__ volatile ("in.h 0x600[r0], %0" : "=r"(select));
    if (select & 0x800u) {
        int line = raster_line();
        if (line >= FIRST_ROW && line < LAST_ROW - 1) {
            const SpecialFloorRow *r = floor_frames[floor_shown].row + line - FIRST_ROW;
            // B=D=0. Matching X scroll and center cancel the pivot term.
            gfx_king_reg_(0x3b, 0);
            gfx_king_reg_(0x38, r->a);
            gfx_king_reg_(0x3a, r->c);
            gfx_king_reg_(0x30, r->x);
            gfx_king_reg_(0x3c, r->x);
            gfx_king_reg_(0x3d, r->y);
            // These act at once. Let the sky's last line finish.
            unsigned wait = HBLANK_WAIT;
            __asm__ volatile ("1:\tadd -1, %0\n\tbne 1b" : "+r"(wait));
            king_set_bat_cg_addr(KING_BG0, 0x28000 >> 10, 0x2000 >> 10);
            king_set_bg_mode(KING_BGMODE_BAT | KING_BGMODE_256_PAL, 0, 0, 0);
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
    gfx_king_reg_(0x39, 0);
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
    special_active = special_ready = special_pending = 0;
}
