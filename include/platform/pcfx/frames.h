#pragma once

// Pose of each OAM matrix: rotation in 1/256 turns, bit 8 X mirror, bit 9 Y mirror.
extern unsigned short PcfxMatrixPose[32];
// The point that each matrix turns its sprite about, in screen pixels.
typedef struct {
    short x, y;
} PcfxPivot;
extern PcfxPivot PcfxMatrixPivot[32];

// Marks boost afterimages. SA2 uses 1, which is also player 2's own palette.
enum { PCFX_TRAIL_PALETTE = 7 };

// Whole-frame size of the latest player-art sprites (body, limbs, afterimages).
enum { PCFX_PLAYER_FRAMES = 16 };
typedef struct {
    unsigned short tile;
    unsigned char w, h, flip, pad;
} PcfxPlayerFrame;
extern PcfxPlayerFrame PcfxPlayerFrames[PCFX_PLAYER_FRAMES];
