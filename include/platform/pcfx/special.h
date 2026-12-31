#pragma once

// One floor line as KING BG0 takes it: matrix A and C, then the texel at the
// left edge of the picture. The floor reaches the last line.
enum { SPECIAL_FLOOR_TOP = 100, SPECIAL_FLOOR_END = 240 };
typedef struct { unsigned short a, c, x, y; } SpecialFloorRow;
extern SpecialFloorRow *PcfxSpecialRows(unsigned angle);
