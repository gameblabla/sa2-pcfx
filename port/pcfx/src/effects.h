#pragma once

/*
 * Per-zone HBlank / raster band-scroll effects driven live from SA2's engine state.
 *
 * Uses KING BG3 scroll registers (0x36 = HOFS, 0x37 = VOFS) synced to the
 * active scanline during gameplay only (stopped before any CD access or stage
 * transition). Consecutive scanlines with identical (bx, by) are run-length
 * merged so flat sky rows cost zero writes and molten lava waves update every
 * changing scanline cleanly.
 */

enum { EFFECTS_MAX_BANDS = 128 };

typedef struct {
    unsigned short line;
    unsigned short bx;
    unsigned short by;
} HBlankBand;

static HBlankBand fx_bands[EFFECTS_MAX_BANDS];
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
        for (unsigned y = 0; y < 240u - 1u; y += 2u) {
            unsigned bx = p->hblank_offsets[y * 2];
            unsigned by = p->hblank_offsets[y * 2 + 1];
            push_band(y, bx, by);
        }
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
static void effects_timer_stop(void)
{
    fx_band_count = 0;
}

static void apply_zone_effects(const StageView *p, int cam_x)
{
    build_zone_bands(p, cam_x);
    if (fx_band_count) {
        king_set_scroll(KING_BG3, fx_bands[0].bx, fx_bands[0].by);
    }
}

/* Apply queued scanline bands across the full active display without aborting
 * early during VBlank or mid-screen on a fast V810 poll loop. */
static void apply_pending_bands_this_frame(void)
{
    if (fx_band_count <= 1u) return;
    unsigned next = 1u;
    int prev_r = tetsu_get_raster();
    /* If we are still in VBlank tail (lines 240..261), wait for wrap to active line 0. */
    if (prev_r >= 240) {
        for (unsigned w = 0; w < 60000u; w++) {
            int r = tetsu_get_raster();
            if (r < 240) { prev_r = r; break; }
        }
    }
    if (prev_r >= 240) return;
    /* Track scanlines through line 239 with a generous watchdog so we never hang. */
    for (unsigned guard = 0; guard < 260000u && next < fx_band_count; guard++) {
        int r = tetsu_get_raster();
        if (r >= 242 || r < prev_r) break;
        prev_r = r;
        while (next < fx_band_count && r >= (int)fx_bands[next].line) {
            king_set_scroll(KING_BG3, fx_bands[next].bx, fx_bands[next].by);
            next++;
        }
    }
}
#endif
