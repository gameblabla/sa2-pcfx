#pragma once

// One floor line as KING BG0 takes it: its matrix, in 1/256 texels. The scroll
// and center never change, as in FE_game. Y scroll -SPECIAL_FLOOR_PIVOT puts row
// i at a factor of i - PIVOT, so B and D times that are the texel at the left
// edge, with its fraction. The factor is small near the camera, where a texel is
// widest: -4 on the last line still reaches every texel of the 1024. The floor
// reaches the last line.
enum { SPECIAL_FLOOR_TOP = 100, SPECIAL_FLOOR_END = 240, SPECIAL_FLOOR_PIVOT = 243 };
typedef struct { short a, b, c, d; } SpecialFloorRow;
// The music that follows the jingle just started: a CD seeks to it meanwhile.
extern void PcfxAudioCue(unsigned song);
extern SpecialFloorRow *PcfxSpecialRows(unsigned angle);
