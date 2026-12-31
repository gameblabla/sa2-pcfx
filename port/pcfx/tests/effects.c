#include <assert.h>
#include "play.h"
#include "effects.h"

int main(void)
{
    static unsigned short offsets[240 * 2];
    for (int i = 0; i < 240; i++) {
        offsets[i * 2] = (unsigned short)(i * 3);
        offsets[i * 2 + 1] = (unsigned short)(i + 10);
    }

    StageView v = {0};
    /* Leaf Forest must retain one scroll through repeated fields. */
    v.level = 0;
    v.bg3_x = 42;
    v.camera_y = 7 << 8;
    build_zone_bands(&v, 256);
    assert(fx_band_count == 1);
    assert(fx_bands[0].line == 0 && fx_bands[0].bx == 42 && fx_bands[0].by == 7);

    /* Zone 2 Act 1: run-length deduplicated per-scanline heat distortion bands. */
    v.level = 4;
    v.hblank_active = 1;
    v.hblank_offsets = offsets;
    build_zone_bands(&v, 100);
    assert(fx_band_count == 120);
    assert(fx_bands[0].bx == 0 && fx_bands[5].line == 10 && fx_bands[5].bx == (10 * 3 & 511));

    /* Zone 2 Boss: must also keep live scanline effect active. */
    v.level = 6;
    build_zone_bands(&v, 100);
    assert(fx_band_count == 120);

    /* Identical consecutive sky lines merge into a single band. */
    static unsigned short flat_and_wave[240 * 2];
    for (int i = 0; i < 240; i++) {
        flat_and_wave[i * 2] = (i < 160) ? 7u : (unsigned short)(7u + (i & 3));
        flat_and_wave[i * 2 + 1] = 20u;
    }
    v.level = 4;
    v.hblank_offsets = flat_and_wave;
    build_zone_bands(&v, 100);
    assert(fx_band_count > 1 && fx_band_count <= 45);
    assert(fx_bands[0].line == 0 && fx_bands[0].bx == 7);
    assert(fx_bands[1].line >= 160);
    v.hblank_offsets = offsets;

    /* Zone 3: 16 parallax bands. */
    v.level = 8;
    build_zone_bands(&v, 100);
    assert(fx_band_count == 16);
    assert(fx_bands[15].line == 225);

    /* XX: the sky holds still and the planet scrolls from line 89. */
    v.level = 28;
    v.bg3_x = 0;
    v.ticks = 300;
    build_zone_bands(&v, 100);
    assert(fx_band_count == 2);
    assert(fx_bands[0].bx == 0 && fx_bands[1].line == 89 && fx_bands[1].bx == (300 & 255));

    /* TA53: the planet stays in the middle whatever the camera does. */
    v.level = 29;
    v.bg3_x = 77;
    v.bg3_y = 33;
    v.ticks = 1000;
    build_zone_bands(&v, 500);
    assert(fx_band_count == 1);
    assert(fx_bands[0].line == 0 && fx_bands[0].bx == 0 && fx_bands[0].by == 0);
    v.bg3_y = 0;

    /* Sky Canyon boss: clouds speed up toward the bottom. */
    static unsigned char shifts[160];
    for (int i = 0; i < 160; i++) shifts[i] = i < 130 ? 6 : 2;
    v.level = 18;
    v.course_time = 640;
    v.cloud_shifts = shifts;
    build_zone_bands(&v, 100);
    assert(fx_band_count == 3);
    assert(fx_bands[1].line == 107 && fx_bands[1].bx == 20);
    assert(fx_bands[2].line == 131 && fx_bands[2].bx == 320);

    /* Zone 5: 8 cloud bands. */
    v.level = 16;
    build_zone_bands(&v, 100);
    assert(fx_band_count == 8);
    assert(fx_bands[1].line == 144);

    /* Zone 6: circuit wave bands. */
    v.level = 20;
    build_zone_bands(&v, 100);
    assert(fx_band_count == 12);

    /* Zone 7: inside/outside BG transition. */
    v.level = 24;
    v.zone7_bg = 0;
    v.bg3_y = 10;
    build_zone_bands(&v, 160);
    assert(fx_band_count == 1 && fx_bands[0].bx == 10 && fx_bands[0].by == 10);
    v.zone7_bg = 1;
    build_zone_bands(&v, 160);
    assert(fx_band_count == 1 && fx_bands[0].bx == 20 && fx_bands[0].by == 138);
    return 0;
}
