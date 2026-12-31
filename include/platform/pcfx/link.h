#pragma once

#include "console.h"

// What one view of a local match needs to know about its console.
typedef struct {
    int x, y; // The player
    int camera_x, camera_y;
    int other_x, other_y; // The opponent, as this console sees it
    int rings, rank; // Rank -1 until decided, then 0 won, 1 lost, 4 drew
    unsigned time, other_tile;
    int veil; // Strength of an attack that hides the view, 0 to 3
    int bg3_x, bg3_y;
    int zone7_bg;
    int body_x, body_y; // Where this console draws its own player
} LinkView;

enum { LINK_ZONE_RACE, LINK_RING_HUNT };
extern PCFX_SHARED int PcfxLinkMode;

int PcfxLinkStart(unsigned level);
void PcfxLinkStop(void);
void PcfxLinkExec(unsigned id);
void PcfxLinkCheer(void);
void PcfxLinkPresent(unsigned id, LinkView *view);
unsigned PcfxLinkProgress(int x);
unsigned char *PcfxSecondDirectory(void);
unsigned PcfxZoneCleared(unsigned zone);
