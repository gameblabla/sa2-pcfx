#include <assert.h>
#include "input.h"
static void advance_controls(Controls *state, unsigned raw, int x, int y) { read_controls(state, raw); pan(state, x, y); }

int main(void)
{
    const unsigned mapping[] = {
        JOY_I, JOY_II, JOY_SELECT, JOY_RUN, JOY_RIGHT, JOY_LEFT,
        JOY_UP, JOY_DOWN, JOY_IV, JOY_III
    };
    for (unsigned raw = 0; raw < 65536; ++raw) {
        unsigned expected = 0;
        for (unsigned i = 0; i < 10; ++i)
            if (raw & mapping[i])
                expected |= 1u << i;
        assert(translate_pad(raw) == expected);
    }

    const struct {
        unsigned raw, held, pressed, released;
        int paused, x, y;
    } ticks[] = {
        { JOY_RIGHT, 16, 16, 0, 0, 4, 10 },
        { JOY_RIGHT | JOY_I, 17, 1, 0, 0, 28, 10 },
        { JOY_RIGHT | JOY_I | JOY_RUN, 25, 8, 0, 1, 28, 10 },
        { JOY_RIGHT | JOY_RUN, 24, 0, 1, 1, 28, 10 },
        { JOY_IV, 256, 256, 24, 1, 28, 10 },
        { JOY_IV | JOY_RUN, 264, 8, 0, 0, 28, 10 },
        { JOY_DOWN | JOY_RIGHT, 144, 144, 264, 0, 30, 12 },
        { JOY_LEFT | JOY_RIGHT | JOY_UP | JOY_DOWN, 240, 96, 0, 0, 30, 12 },
        { JOY_I | JOY_UP | JOY_LEFT, 97, 1, 144, 0, 6, 0 },
        { JOY_I | JOY_UP | JOY_LEFT, 97, 0, 0, 0, 0, 0 },
        { 0, 0, 0, 97, 0, 0, 0 }
    };
    Controls state = { .y = 10 };
    for (unsigned i = 0; i < sizeof ticks / sizeof ticks[0]; ++i) {
        advance_controls(&state, ticks[i].raw, 30, 12);
        assert(state.held == ticks[i].held && state.pressed == ticks[i].pressed);
        assert(state.released == ticks[i].released && state.paused == ticks[i].paused);
        assert(state.x == ticks[i].x && state.y == ticks[i].y);
    }
}
