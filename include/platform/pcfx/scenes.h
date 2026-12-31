#pragma once

// Scene banks packed by port/pcfx/tools/scenes.py.
enum {
    PCFX_SCENE_FINAL_FALL = 0, // One per character
    PCFX_SCENE_FINAL_LAND = 5, // One per character
    PCFX_SCENE_EXTRA_FALL = 10,
    PCFX_SCENE_CREDITS_FINAL = 11,
    PCFX_SCENE_CREDITS_EXTRA = 12,
    PCFX_SCENE_MESSAGES = 13,
};

extern void PcfxSceneEnter(unsigned scene);
extern void PcfxSceneDusk(void);
extern void PcfxSceneGlow(unsigned step);

// These scenes mix literal GBA positions with the display macros. The scene
// renderer centers the GBA picture, so both have to mean 240x160.
#undef DISPLAY_WIDTH
#undef DISPLAY_HEIGHT
#define DISPLAY_WIDTH  240
#define DISPLAY_HEIGHT 160
