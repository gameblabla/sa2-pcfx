#if PLATFORM_PCFX
#include "global.h"
#include "core.h"
#include "platform/shared/dma.h"

extern void GetInput(void);
extern void wait_pcfx_field(void);
extern unsigned pcfx_keys(void);
static int reset_requested;

void SoftReset(u32 flags)
{
    (void)flags;
    reset_requested = 1;
}

void VBlankIntrWait(void)
{
    wait_pcfx_field();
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

void sample_game_input(unsigned *held, unsigned *pressed, unsigned *released)
{
    REG_VCOUNT = 0;
    REG_DISPSTAT &= ~DISPSTAT_VBLANK;
    REG_KEYINPUT = ~pcfx_keys();
    GetInput();
    *held = gInput;
    *pressed = gPressedKeys;
    *released = gReleasedKeys;
}

#endif
