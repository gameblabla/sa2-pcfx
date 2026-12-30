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
    /* Zone 1: exact water/sky split at line 112. */
    v.level = 0;
    v.bg3_x = 42;
    v.bg3_y = 7;
    build_zone_bands(&v, 256);
    assert(fx_band_count == 2);
    assert(fx_bands[0].line == 0 && fx_bands[0].bx == 0 && fx_bands[0].by == 0);
    assert(fx_bands[1].line == 112 && fx_bands[1].bx == 42 && fx_bands[1].by == 7);

    /* Zone 2: heat distortion bands from live HBlank table. */
    v.level = 4;
    v.hblank_active = 1;
    v.hblank_offsets = offsets;
    build_zone_bands(&v, 100);
    assert(fx_band_count == 11);
    assert(fx_bands[0].bx == 0 && fx_bands[5].line == 168 && fx_bands[5].bx == (168 * 3 & 511));

    /* Zone 3: 16 parallax bands. */
    v.level = 8;
    build_zone_bands(&v, 100);
    assert(fx_band_count == 16);
    assert(fx_bands[15].line == 225);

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
