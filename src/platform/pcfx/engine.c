#if PLATFORM_PCFX
#include "global.h"
#include "core.h"
#include "platform/shared/dma.h"

extern void wait_pcfx_field(void);
__attribute__((weak)) void PcfxVBlankCommit(void) {}
static int reset_requested;

void SoftReset(u32 flags)
{
    (void)flags;
    reset_requested = 1;
}

void VBlankIntrWait(void)
{
    wait_pcfx_field();
    PcfxVBlankCommit();
    REG_VCOUNT = DISPLAY_HEIGHT + 1;
    REG_DISPSTAT |= DISPSTAT_VBLANK;
    RunDMAs(DMA_VBLANK);
    if (REG_IME && (REG_IE & INTR_FLAG_VBLANK) && (REG_DISPSTAT & DISPSTAT_VBLANK_INTR)) {
        REG_IF = INTR_FLAG_VBLANK;
        INTR_VECTOR();
        REG_IF = 0;
    }
}

int take_reset_request(void)
{
    int pending = reset_requested;
    reset_requested = 0;
    return pending;
}

void run_game_frame(unsigned *held, unsigned *pressed, unsigned *released)
{
    EngineMainLoop();
    *held = gInput;
    *pressed = gPressedKeys;
    *released = gReleasedKeys;
}

#endif
