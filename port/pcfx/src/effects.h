#pragma once

/*
 * Per-zone HBlank / raster band-scroll effects and dynamic sprite/BG1
 * occlusion switching driven live from SA2's engine state.
 *
 * Uses KING BG3 scroll registers (0x36 = HOFS, 0x37 = VOFS) synced to the
 * active scanline via a lightweight PC-FX hardware timer IRQ (level 9) during
 * gameplay only (stopped before any CD access or stage transition).
 */

#ifdef PCFX_DISC
#include <pcfx/timer.h>
#include <pcfx/v810.h>
#endif

enum { EFFECTS_MAX_BANDS = 16 };

typedef struct {
    unsigned short line;
    unsigned short bx;
    unsigned short by;
} HBlankBand;

static HBlankBand fx_bands[EFFECTS_MAX_BANDS];
static unsigned fx_band_count;
#ifdef PCFX_DISC
static int fx_last_obj_prio = -1;
#endif

static void build_zone_bands(const StageView *p, int cam_x)
{
    unsigned zone = (unsigned)p->level / 4u;
    unsigned act = (unsigned)p->level % 4u;
    fx_band_count = 0;

    if (act >= 2u || zone >= 7u) {
        fx_bands[0].line = 0;
        fx_bands[0].bx = (unsigned short)((p->bg3_x ? p->bg3_x : (cam_x >> 4)) & 511);
        fx_bands[0].by = (unsigned short)(p->bg3_y & 511);
        fx_band_count = 1;
        return;
    }

    if (zone == 0u) {
        /* Zone 1 (Leaf Forest): exact sky/water split at line 112 (GBA 72 + 40). */
        fx_bands[0].line = 0;
        fx_bands[0].bx = 0;
        fx_bands[0].by = 0;
        fx_bands[1].line = 112;
        fx_bands[1].bx = (unsigned short)(p->bg3_x & 511);
        fx_bands[1].by = (unsigned short)(p->bg3_y & 511);
        fx_band_count = 2;
        return;
    }

    if (zone == 1u && p->hblank_active && p->hblank_offsets) {
        /* Zone 2 (Hot Crater): sky + heat-distortion shimmer from SA2's live HBlank table. */
        static const unsigned short z2_lines[] = { 0, 80, 120, 144, 156, 168, 180, 192, 204, 216, 228 };
        for (unsigned i = 0; i < sizeof z2_lines / sizeof z2_lines[0]; i++) {
            unsigned y = z2_lines[i];
            fx_bands[i].line = (unsigned short)y;
            fx_bands[i].bx = (unsigned short)(p->hblank_offsets[y * 2] & 511);
            fx_bands[i].by = (unsigned short)(p->hblank_offsets[y * 2 + 1] & 511);
        }
        fx_band_count = sizeof z2_lines / sizeof z2_lines[0];
        return;
    }

    if (zone == 2u && p->hblank_active && p->hblank_offsets) {
        /* Zone 3 (Music Plant): 16-band parallax sampled from SA2's live table. */
        for (unsigned i = 0; i < 16u; i++) {
            unsigned y = i * 15u;
            fx_bands[i].line = (unsigned short)y;
            fx_bands[i].bx = (unsigned short)(p->hblank_offsets[y * 2 + 1] & 511);
            fx_bands[i].by = (unsigned short)(p->bg3_y & 511);
        }
        fx_band_count = 16;
        return;
    }

    if (zone == 4u && p->hblank_active && p->hblank_offsets) {
        /* Zone 5 (Sky Canyon): 8 parallax cloud bands. */
        static const unsigned short z5_lines[] = { 0, 144, 150, 156, 168, 180, 192, 216 };
        for (unsigned i = 0; i < sizeof z5_lines / sizeof z5_lines[0]; i++) {
            unsigned y = z5_lines[i];
            fx_bands[i].line = (unsigned short)y;
            fx_bands[i].bx = (unsigned short)(p->hblank_offsets[y * 2] & 511);
            fx_bands[i].by = (unsigned short)(p->bg3_y & 511);
        }
        fx_band_count = sizeof z5_lines / sizeof z5_lines[0];
        return;
    }

    if (zone == 5u && p->hblank_active && p->hblank_offsets) {
        /* Zone 6 (Techno Base): circuit wave bands from live table. */
        for (unsigned i = 0; i < 12u; i++) {
            unsigned y = i * 20u;
            fx_bands[i].line = (unsigned short)y;
            fx_bands[i].bx = (unsigned short)(p->hblank_offsets[y * 2] & 511);
            fx_bands[i].by = (unsigned short)(p->hblank_offsets[y * 2 + 1] & 511);
        }
        fx_band_count = 12;
        return;
    }

    if (zone == 6u) {
        /* Zone 7 (Egg Utopia): inside/outside BG transition via gPlayer.unk99[15]. */
        fx_bands[0].line = 0;
        fx_bands[0].bx = (unsigned short)((p->zone7_bg ? (cam_x >> 3) : (cam_x >> 4)) & 511);
        fx_bands[0].by = (unsigned short)((p->bg3_y + (p->zone7_bg ? 128 : 0)) & 511);
        fx_band_count = 1;
        return;
    }

    fx_bands[0].line = 0;
    fx_bands[0].bx = (unsigned short)((p->bg3_x ? p->bg3_x : (cam_x >> 4)) & 511);
    fx_bands[0].by = (unsigned short)(p->bg3_y & 511);
    fx_band_count = 1;
}

#ifdef PCFX_DISC
static void effects_timer_stop(void)
{
    fx_band_count = 0;
}

static void update_occlusion(const StageView *p)
{
    /* SA2 priority 0/1 = player in front of front terrain (BG1);
     * priority 2/3 = BG1 occludes player. Both SATs share one Tetsu sprite priority.
     * Give the HUD precedence whenever the engine submits it. */
    int want_front = (hud_visible || p->obj_prio <= 1) ? 1 : 0;
    if (want_front == fx_last_obj_prio) return;
    fx_last_obj_prio = want_front;
    if (want_front)
        tetsu_set_priorities(6, 5, 2, 4, 3, 1, 7);
    else
        tetsu_set_priorities(6, 4, 2, 5, 3, 1, 7);
}

static void apply_zone_effects(const StageView *p, int cam_x)
{
    update_occlusion(p);
    build_zone_bands(p, cam_x);
    if (fx_band_count) {
        king_set_scroll(KING_BG3, fx_bands[0].bx, fx_bands[0].by);
    }
}

/* Apply queued scanline bands safely during the active frame (no IRQ/0x600 hazard). */
static void apply_pending_bands_this_frame(void)
{
    if (fx_band_count <= 1) return;
    unsigned next = 1;
    /* Guard against any missed/late frame with a bounded iteration cap. */
    for (unsigned guard = 0; guard < 12000u && next < fx_band_count; guard++) {
        int r = tetsu_get_raster();
        if (r >= 245) break;
        if (r >= (int)fx_bands[next].line) {
            king_set_scroll(KING_BG3, fx_bands[next].bx, fx_bands[next].by);
            next++;
        }
    }
}
#endif
