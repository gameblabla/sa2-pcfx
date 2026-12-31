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

// Extended OAM leaves word 3 unused. Only the leading entry of a
// character frame owns a native pose. Sizes are multiples of eight pixels.
enum { PCFX_BODY = 0x8000, PCFX_COMPANION = 0x4000 };
static inline unsigned PcfxFrameSize(unsigned w, unsigned h, unsigned flip)
{
    return PCFX_BODY | ((flip & 3) << 12) | ((h >> 3) << 6) | (w >> 3);
}
static inline int PcfxFrameWidth(unsigned tag) { return (tag & 63) * 8; }
static inline int PcfxFrameHeight(unsigned tag) { return ((tag >> 6) & 63) * 8; }
