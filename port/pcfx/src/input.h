#pragma once
#include <pcfx/contrlr.h>

enum {
    KEY_A = 1, KEY_B = 2, KEY_SELECT = 4, KEY_START = 8,
    KEY_RIGHT = 16, KEY_LEFT = 32, KEY_UP = 64, KEY_DOWN = 128,
    KEY_R = 256, KEY_L = 512
};

typedef struct {
    unsigned held, pressed, released;
    int x, y, paused;
} Controls;

static unsigned translate_pad(unsigned raw)
{
    return (raw & (JOY_I | JOY_II))
        | ((raw & (JOY_SELECT | JOY_RUN)) >> 4)
        | ((raw & JOY_III) << 7) | ((raw & JOY_IV) << 5)
        | ((raw & JOY_RIGHT) >> 5) | ((raw & JOY_LEFT) >> 6)
        | ((raw & JOY_UP) >> 2) | ((raw & JOY_DOWN) >> 3);
}

static int clamp(int x, int max)
{
    return x < 0 ? 0 : x > max ? max : x;
}

static inline void read_controls(Controls *state, unsigned raw)
{
    unsigned keys = translate_pad(raw);
    state->pressed = keys & ~state->held;
    state->released = state->held & ~keys;
    state->held = keys;
    if (state->pressed & KEY_START)
        state->paused ^= 1;
}

static void pan(Controls *state, int max_x, int max_y)
{
    unsigned keys = state->held;
    if (state->paused)
        return;

    int speed = (keys & KEY_A) ? 24 : 4;
    int dx = !!(keys & KEY_RIGHT) - !!(keys & KEY_LEFT);
    int dy = !!(keys & KEY_DOWN) - !!(keys & KEY_UP);
    state->x = clamp(state->x + speed * dx, max_x);
    state->y = clamp(state->y + speed * dy, max_y);
}
