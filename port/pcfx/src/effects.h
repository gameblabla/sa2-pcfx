#pragma once

#include "memory.h"

/*
 * Per-zone HBlank / raster band-scroll effects driven live from SA2's engine state.
 *
 * A game tick lasts several fields. KING's raster interrupt repeats the BG3
 * scroll bands on every one of them, and applies new scrolls in vertical blank
 * together with the sprite tables. It runs during gameplay only and stops
 * before any CD access. Consecutive scanlines with identical (bx, by) are
 * run-length merged so flat sky rows cost no interrupts.
 */

enum {
    EFFECTS_MAX_BANDS = 128,
    RASTER_BLANK = 4,   // Vertical blank, after the SATB transfer starts.
    RASTER_TOP = 22,    // Raster count of the first picture line.
    RASTER_LAST = RASTER_TOP + 240,
    RASTER_END = 0x7fff // Count of the entry after the last band
};

typedef struct {
    unsigned short line;
    unsigned short bx;
    unsigned short by;
    unsigned short count; // Written during the line above its first one
} HBlankBand;

// One table is shown while the other is built.
static LOW_RAM HBlankBand fx_tables[2][EFFECTS_MAX_BANDS + 1];
static HBlankBand *fx_bands = fx_tables[0];
static unsigned fx_band_count;

static void push_band(unsigned line, unsigned bx, unsigned by)
{
    bx &= 511u;
    by &= 511u;
    if (fx_band_count && fx_bands[fx_band_count - 1].bx == bx && fx_bands[fx_band_count - 1].by == by)
        return;
    if (fx_band_count >= EFFECTS_MAX_BANDS) return;
    fx_bands[fx_band_count].line = (unsigned short)line;
    fx_bands[fx_band_count].bx = (unsigned short)bx;
    fx_bands[fx_band_count].by = (unsigned short)by;
    fx_bands[fx_band_count].count = (unsigned short)(line + RASTER_TOP - 1);
    fx_band_count++;
}

static void build_zone_bands(const StageView *p, int cam_x)
{
    unsigned zone = (unsigned)p->level / 4u;
    unsigned act = (unsigned)p->level % 4u;
    fx_band_count = 0;

    if (zone == 1u && p->hblank_active && p->hblank_offsets) {
        /* Zone 2 (Hot Crater) Acts 1, 2, AND Boss: run-length deduplicated
         * per-scanline sky + molten lava shimmer from SA2's live HBlank table. */
        typedef unsigned __attribute__((may_alias)) Pair;
        const Pair *pair = (const Pair *)p->hblank_offsets;
        HBlankBand *band = fx_bands;
        unsigned last = ~0u;
        for (unsigned y = 0; y < 240u - 1u; y += 2u, pair += 2) {
            unsigned both = *pair & 0x01ff01ffu;
            if (both == last) continue;
            last = both;
            band->line = (unsigned short)y;
            band->bx = (unsigned short)both;
            band->by = (unsigned short)(both >> 16);
            band->count = (unsigned short)(y + RASTER_TOP - 1);
            band++;
        }
        fx_band_count = (unsigned)(band - fx_bands);
        return;
    }

    if (p->level == 2) {
        /* Leaf Forest boss: HBlankCB_801E434. */
        push_band(0, (unsigned)p->bg3_x, (unsigned)p->bg3_y);
        push_band(74, (unsigned)p->ticks >> 4, (unsigned)p->bg3_y);
        return;
    }

    if (p->level == 18) {
        /* Sky Canyon boss: HBlankCB_BgUpdateZone5ActBoss. */
        push_band(0, (unsigned)p->bg3_x, (unsigned)p->bg3_y);
        for (unsigned y = 106; y < 160u; y++)
            push_band(y + 1, p->course_time >> (p->cloud_shifts[y] - 1u), (unsigned)p->bg3_y);
        return;
    }

    if (p->level == 29) {
        /* True Area 53: the planet hangs still in the middle of the picture. */
        push_band(0, 0, 0);
        return;
    }

    if (p->level == 28) {
        /* XX: the planet turns below the stars. HBlankCB_BgUpdateZoneFinalActXX. */
        push_band(0, (unsigned)p->bg3_x, (unsigned)p->bg3_y);
        push_band(89, (unsigned)p->ticks & 255u, (unsigned)p->bg3_y);
        return;
    }

    if (act >= 2u || zone >= 7u) {
        push_band(0, (unsigned)(p->bg3_x ? p->bg3_x : (cam_x >> 4)), (unsigned)p->bg3_y);
        return;
    }

    if (zone == 0u) {
        // BG0 already scrolls the clouds independently. Keep the distant
        // scenery latched across repeated fields, including slow game ticks.
        push_band(0, (unsigned)p->bg3_x, (unsigned)(p->camera_y >> 8));
        return;
    }

    if (zone == 2u && p->hblank_active && p->hblank_offsets) {
        /* Zone 3 (Music Plant): 16-band parallax sampled from SA2's live table. */
        for (unsigned i = 0; i < 16u; i++) {
            unsigned y = i * 15u;
            push_band(y, p->hblank_offsets[y * 2 + 1], (unsigned)p->bg3_y);
        }
        return;
    }

    if (zone == 4u && p->hblank_active && p->hblank_offsets) {
        /* Zone 5 (Sky Canyon): 8 parallax cloud bands. */
        static const unsigned short z5_lines[] = { 0, 144, 150, 156, 168, 180, 192, 216 };
        for (unsigned i = 0; i < sizeof z5_lines / sizeof z5_lines[0]; i++) {
            unsigned y = z5_lines[i];
            push_band(y, p->hblank_offsets[y * 2], (unsigned)p->bg3_y);
        }
        return;
    }

    if (zone == 5u && p->hblank_active && p->hblank_offsets) {
        /* Zone 6 (Techno Base): circuit wave bands from live table. */
        for (unsigned i = 0; i < 12u; i++) {
            unsigned y = i * 20u;
            push_band(y, p->hblank_offsets[y * 2], p->hblank_offsets[y * 2 + 1]);
        }
        return;
    }

    if (zone == 6u) {
        /* Zone 7 (Egg Utopia): inside/outside BG transition via gPlayer.unk99[15]. */
        push_band(0, (unsigned)(p->zone7_bg ? (cam_x >> 3) : (cam_x >> 4)),
                  (unsigned)(p->bg3_y + (p->zone7_bg ? 128 : 0)));
        return;
    }

    push_band(0, (unsigned)(p->bg3_x ? p->bg3_x : (cam_x >> 4)), (unsigned)p->bg3_y);
}

#ifdef PCFX_DISC
#include <pcfx/v810.h>

typedef struct {
    unsigned short scroll[3][2]; // BG0, BG1, BG2
    int split;
    unsigned count;
    const HBlankBand *bands;
} RasterFrame;

static RasterFrame raster_frames[2];
static volatile int raster_shown, raster_pending, raster_running;
volatile unsigned raster_fields;

// The counter can return one bad sample while it changes.
static int raster_line(void)
{
    int a, b = tetsu_get_raster();
    do {
        a = b;
        b = tetsu_get_raster();
    } while (a != b);
    return a;
}

// Shared with raster.S, which writes the bands.
LOW_RAM struct { unsigned saved[4]; const HBlankBand *volatile next; } raster_page;
void raster_line_irq(void);
static const HBlankBand raster_idle = { .count = RASTER_END };

// Sprite palettes to write in the next blank, a bit each. The write shows as
// dots inside the picture, and the last picture may still use the old colors.
static volatile unsigned palette_queue;
static volatile int palette_busy; // The main loop is writing palettes itself.
static void palette_blank(void);

// The interrupt outside the picture.
void raster_blank(void)
{
    const RasterFrame *f = &raster_frames[raster_shown];
    int changed = raster_pending;
    if (changed) {
        raster_pending = 0;
        raster_shown ^= 1;
        f = &raster_frames[raster_shown];
        if (palette_queue && !palette_busy) palette_blank();
    }
    if (f->split || changed) {
        king_set_scroll(KING_BG0, f->scroll[0][0], f->scroll[0][1]);
        king_set_scroll(KING_BG1, f->scroll[1][0], f->scroll[1][1]);
        king_set_scroll(KING_BG2, f->scroll[2][0], f->scroll[2][1]);
    }
    const HBlankBand *next = &raster_idle;
    if (f->count) {
        king_set_scroll(KING_BG3, f->bands[0].bx, f->bands[0].by);
        next = f->bands + 1;
    }
    raster_page.next = next;
    gfx_king_reg_(0x44, next->count == RASTER_END ? RASTER_BLANK : next->count);
    raster_fields++;
}

static void raster_stop(void)
{
    if (!raster_running) return;
    irq_disable();
    raster_running = 0;
    raster_pending = 0;
    gfx_king_reg_(0x40, 0);
    if (palette_queue) palette_blank();
}

static void raster_start(void)
{
    if (raster_running) return;
    raster_frames[raster_shown].count = 0;
    raster_page.next = &raster_idle;
    raster_running = 1;
    irq_set_raw_handler(0xD, raster_line_irq);
    irq_set_mask(0xFB);     // KING only
    irq_set_level(8);
    gfx_king_reg_(0x44, RASTER_BLANK);
    gfx_king_reg_(0x40, 2);
    irq_enable();
}

static void effects_timer_stop(void)
{
    fx_band_count = 0;
    raster_stop();
}

// After a tick that ran past its field, start the next one at once. The clock
// keeps its pace and the picture repeats one field instead of losing a tick.
static unsigned tick_field;
#ifdef PCFX_TEST_STATS
volatile unsigned tick_lines; // How long the last tick took. A field has 263.
#endif

static int tick_is_late(void)
{
    if (!raster_running || (int)(raster_fields - tick_field - 1) < 0) return 0;
    // Forget longer delays, such as a disc access.
    if (raster_fields - tick_field > 2) tick_field = raster_fields;
    else tick_field++;
    return 1;
}

// The field that just began counts from its vertical blank interrupt.
static void tick_begins(void)
{
    tick_field = raster_fields + (raster_line() < RASTER_BLANK);
}

// The previous frame has to be on screen before its table can be replaced.
static void raster_wait_shown(void)
{
    unsigned start = raster_fields;
    while (raster_running && raster_pending && raster_fields - start < 2) {}
}

// SATB transfers and scrolls take effect in the same vertical blank only if
// both are queued before it starts.
static void raster_avoid_blank(void)
{
    int line;
    do line = raster_line(); while (line >= RASTER_LAST - 14 || line <= RASTER_BLANK + 2);
}

static void present_scroll(const StageView *p, int x, int y)
{
    fx_bands = fx_tables[raster_shown ^ 1];
    build_zone_bands(p, x);
    fx_bands[fx_band_count].count = RASTER_END;
    RasterFrame *f = &raster_frames[raster_shown ^ 1];
    // BG0 shows its sub-screen past 512. The clouds repeat every 256.
    f->scroll[0][0] = p->bg0_x & 255;
    f->scroll[0][1] = p->bg0_y & 511;
    f->scroll[1][0] = f->scroll[2][0] = x & 511;
    f->scroll[1][1] = f->scroll[2][1] = y & 511;
    f->split = 0;
    f->count = fx_band_count;
    f->bands = fx_bands;
    raster_start();
}
#endif
