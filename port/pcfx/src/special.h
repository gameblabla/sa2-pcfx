#pragma once

// The original world task supplies one 8.8 transform per visible line.
// Both maps stay resident. The final 48 KiB of the act window holds the
// 1024-square floor as an indexed map and KING byte-ordered characters.
enum { FLOOR_OFFSET = 0x48000, FLOOR_TOP = 60, FLOOR_END = 160 };
typedef struct {
    short pa, pb, pc, pd;
    int x, y;
} SpecialLine;

// player_dir is free until the next act reloads the player.
typedef struct { u16 a, c, x, y; } FloorRow;
typedef struct { FloorRow row[FLOOR_END - FLOOR_TOP]; int sky; } FloorFrame;
_Static_assert(2*sizeof(FloorFrame) <= sizeof player_dir, "special frames");
static FloorFrame *const floor_frames = (FloorFrame *)player_dir;
static volatile unsigned floor_shown;
static int special_ready;

void PcfxSpecialStageEnter(unsigned character, unsigned zone)
{
    if (zone >= 7 || character >= 5) { errors |= 0x8000; return; }
    PcfxSceneEnter(SCENE_SPECIAL + character);
    if (!scene_active) return;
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
// Switch from the sky to the floor at the horizon, then back to the sky's
// blank rows below the picture. Scroll and matrix writes latch at HSYNC.
enum { FIRST_ROW = RASTER_TOP + SCENE_TOP + FLOOR_TOP - 1,
       LAST_ROW = RASTER_TOP + SCENE_TOP + FLOOR_END - 1 };

static inline void special_sky(int scroll)
{
    king_set_bat_cg_addr(KING_BG0, 0x24000 >> 10, 0x6000 >> 10);
    king_set_bg_mode(KING_BGMODE_BAT | KING_BGMODE_16_PAL, 0, 0, 0);
    gfx_king_reg_(0x38, 256);
    gfx_king_reg_(0x3a, 0);
    gfx_king_reg_(0x3b, 256);
    king_set_scroll(KING_BG0, (scroll - SCENE_LEFT) & 255, 0);
}

static void special_irq(void)
{
    unsigned select;
    __asm__ volatile ("in.h 0x600[r0], %0" : "=r"(select));
    if (select & 0x800u) {
        const FloorFrame *frame = floor_frames + floor_shown;
        for (;;) {
            int line = raster_line();
            if (line < FIRST_ROW || line >= LAST_ROW) {
                special_sky(frame->sky);
                gfx_king_reg_(0x44, FIRST_ROW);
                break;
            }
            const FloorRow *r = frame->row + line - FIRST_ROW;
            if (line == FIRST_ROW) {
                king_set_bat_cg_addr(KING_BG0, 0x28000 >> 10, 0x2000 >> 10);
                king_set_bg_mode(KING_BGMODE_BAT | KING_BGMODE_256_PAL, 0, 0, 0);
                gfx_king_reg_(0x3b, 0);
            }
            // B=D=0. Matching X scroll and center cancel the pivot term.
            gfx_king_reg_(0x38, r->a);
            gfx_king_reg_(0x3a, r->c);
            gfx_king_reg_(0x30, r->x);
            gfx_king_reg_(0x3c, r->x);
            gfx_king_reg_(0x3d, r->y);
            gfx_king_reg_(0x44, line + 1);
            if (raster_line() == line) break;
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
    special_sky(floor_frames[floor_shown].sky);
    king_enable_microprogram();
    irq_set_handler(0xD, special_irq);
    irq_set_mask(0xFB);
    irq_set_level(8);
    gfx_king_reg_(0x44, FIRST_ROW);
    gfx_king_reg_(0x40, 2);
    irq_enable();
}

static void special_stop(void)
{
    if (!special_running) return;
    irq_disable();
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
        special_sky(floor_frames[floor_shown].sky);
    }
}

void PcfxSpecialProject(const void *transforms, unsigned horizon, unsigned angle)
{
    if (!special_ready || !special_active || horizon != FLOOR_TOP) return;
    const SpecialLine *lines = transforms;
    FloorFrame *frame = floor_frames + (floor_shown ^ 1);
    frame->sky = -(int)angle;
    for (unsigned i = horizon; i < FLOOR_END; i++) {
        const SpecialLine *r = lines + i;
        FloorRow *out = frame->row + i - horizon;
        out->a = r->pa;
        out->c = r->pc;
        out->x = ((r->x - SCENE_LEFT*r->pa + 128) >> 8) & 1023;
        out->y = ((r->y - SCENE_LEFT*r->pc + 128) >> 8) & 1023;
    }
    special_pending = 1;
}

void PcfxSpecialStageExit(void)
{
    special_stop();
    special_active = special_ready = special_pending = 0;
}
