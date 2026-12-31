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

// The title demos' tapes stay compressed: RAM is short.
void LZ77UnCompWram(const void *src, void *dest)
{
    const u8 *in = src;
    u8 *out = dest;
    u8 *end = out + (in[1] | in[2] << 8 | in[3] << 16);
    in += 4;
    while (out < end) {
        unsigned flags = *in++;
        for (unsigned bit = 0; bit < 8 && out < end; bit++, flags <<= 1) {
            if (!(flags & 0x80)) {
                *out++ = *in++;
                continue;
            }
            unsigned length = (in[0] >> 4) + 3;
            const u8 *from = out - (((in[0] & 15) << 8 | in[1]) + 1);
            in += 2;
            while (length-- && out < end) *out++ = *from++;
        }
    }
}
