#pragma once

#include "../../../include/platform/pcfx/frames.h"

// Read-only presentation snapshot. Player and camera use world pixels. Pose anchors use screen pixels.
typedef struct {
    int x, y, vx, vy, grounded, left, ticks, count, camera_x, camera_y;
    const unsigned char *rings;
    const void *oam;
    const unsigned *keys;
    int flip_x, flip_y, anchor_x, anchor_y;
    int rot_scale, rotation, frame_h;
    int bg0_x, bg0_y, bg3_x, bg3_y;
    int level, character;
    int obj_prio, zone7_bg, hblank_active;
    const unsigned short *hblank_offsets;
    unsigned course_time;
    const unsigned char *cloud_shifts; // First 160 lines
    unsigned boss_flash_mask;
    const unsigned short *matrices;
    const PcfxPivot *pivots;
    unsigned matrix; // Of the body
    int dead;
    int pause_quit; // The pause menu's cursor is on QUIT.
} StageView;

extern int PcfxLocal;
extern unsigned PcfxChoices[2];
void PcfxReadStage(StageView *view);
void PcfxStartAct(unsigned level);
void PcfxStartSelectedAct(void);
void PcfxStartCutscene(unsigned group);
int PcfxDemoRunning(void);
void PcfxStartScene(unsigned scene);
unsigned PcfxSelectedCharacter(void);
void PcfxReadBlend(unsigned *control, unsigned *alpha, unsigned *brightness);
