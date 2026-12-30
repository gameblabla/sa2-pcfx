#pragma once

// Read-only presentation snapshot. All positions are in world pixels.
typedef struct {
    int x, y, vx, vy, grounded, left, ticks, count, camera_x, camera_y;
    const unsigned char *rings;
    const void *oam;
    const unsigned *keys;
    int flip_x, flip_y, anchor_x, anchor_y;
    int rot_scale, rotation, frame_h;
} StageView;

void PcfxReadStage(StageView *view);
void PcfxStartAct(unsigned level);
