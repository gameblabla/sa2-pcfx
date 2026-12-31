#pragma once

// One floor line as KING BG0 takes it: matrix A and C, then the texel at the
// left edge of the PC-FX picture. The picture starts 8 pixels before the GBA's.
enum { SPECIAL_FLOOR_TOP = 60, SPECIAL_FLOOR_END = 160, SPECIAL_FLOOR_LEFT = 8 };
typedef struct { unsigned short a, c, x, y; } SpecialFloorRow;
extern SpecialFloorRow *PcfxSpecialRows(unsigned angle);
