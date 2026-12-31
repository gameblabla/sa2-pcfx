#include <stdio.h>
#include "global.h"
#include "platform/shared/dma.h"

struct DMATransfer DMAList[DMA_COUNT] = { 0 };

void RunDMAs(DmaStartTypes type)
{
    for (int dmaNum = 0; dmaNum < DMA_COUNT; dmaNum++) {
        struct DMATransfer *dma = &DMAList[dmaNum];
#if !USE_NEW_DMA
        // Regular GBA order
        u32 dmaCntReg = (&REG_DMA0CNT)[dmaNum * 3];
#else
        // "64 bit" order
        u32 dmaCntReg = (&REG_DMA0CNT)[dmaNum];
#endif
        if (!((dmaCntReg >> 16) & DMA_ENABLE)) {
            dma->control &= ~DMA_ENABLE;
        }

        if ((dma->control & DMA_ENABLE) && (((dma->control & DMA_START_MASK) >> 12) == type)) {
            // printf("DMA%d src=%p, dest=%p, control=%d\n", dmaNum, dma->src, dma->dst, dma->control);
            for (int i = 0; i < dma->size; i++) {
                if ((dma->control) & DMA_32BIT)
                    *dma->dst32 = *dma->src32;
                else
                    *dma->dst16 = *dma->src16;

                // process destination pointer changes
                if (((dma->control) & DMA_DEST_MASK) == DMA_DEST_INC) {
                    if ((dma->control) & DMA_32BIT)
                        dma->dst32++;
                    else
                        dma->dst16++;
                } else if (((dma->control) & DMA_DEST_MASK) == DMA_DEST_DEC) {
                    if ((dma->control) & DMA_32BIT)
                        dma->dst32--;
                    else
                        dma->dst16--;
                } else if (((dma->control) & DMA_DEST_MASK) == DMA_DEST_RELOAD) // TODO
                {
                    if ((dma->control) & DMA_32BIT)
                        dma->dst32++;
                    else
                        dma->dst16++;
                }

                // process source pointer changes
                if (((dma->control) & DMA_SRC_MASK) == DMA_SRC_INC) {
                    if ((dma->control) & DMA_32BIT)
                        dma->src32++;
                    else
                        dma->src16++;
                } else if (((dma->control) & DMA_SRC_MASK) == DMA_SRC_DEC) {
                    if ((dma->control) & DMA_32BIT)
                        dma->src32--;
                    else
                        dma->src16--;
                }
            }

            if (dma->control & DMA_REPEAT) {
                // NOTE: If we change dma->size anywhere above, we need to reset its value here.

                if (((dma->control) & DMA_DEST_MASK) == DMA_DEST_RELOAD) {
#if !USE_NEW_DMA
                    dma->dst = (void *)(uintptr_t)(&REG_DMA0DAD)[dmaNum * 3];
#else
                    dma->dst = (void *)(uintptr_t)(&REG_DMA0DAD)[dmaNum];
#endif
                }
            } else {
                dma->control &= ~DMA_ENABLE;
            }
        }
    }
}

#if PLATFORM_PCFX
// Immediate transfers skip RunDMAs' per-unit decoding. Units are copied in
// ascending order, so overlapping copies and one-word fills behave the same.
static bool32 RunImmediateDMA(struct DMATransfer *dma)
{
    u32 control = dma->control, count = dma->size;
    u32 *dst = dma->dst;
    const u32 *src = dma->src;
    bool32 fixed = (control & DMA_SRC_MASK) == DMA_SRC_FIXED;

    if ((control & (DMA_ENABLE | DMA_START_MASK | DMA_REPEAT | DMA_DEST_MASK)) != DMA_ENABLE
        || (!fixed && (control & DMA_SRC_MASK) != DMA_SRC_INC))
        return FALSE;

    if (fixed) {
        u32 value;
        if (control & DMA_32BIT) {
            value = *src;
        } else {
            value = *(const u16 *)src;
            value |= value << 16;
            if (count && ((uintptr_t)dst & 2)) {
                *(u16 *)dst = value;
                dst = (void *)((u16 *)dst + 1);
                count--;
            }
            if (count & 1) ((u16 *)dst)[count - 1] = value;
            count >>= 1;
        }
        for (; count >= 8; count -= 8, dst += 8) {
            dst[0] = value; dst[1] = value; dst[2] = value; dst[3] = value;
            dst[4] = value; dst[5] = value; dst[6] = value; dst[7] = value;
        }
        while (count--) *dst++ = value;
    } else {
        const u16 *src16;
        u16 *dst16;
        // Words copy like halfwords only when neither end is misaligned and a
        // forward overlap is at least one block away.
        if ((control & DMA_32BIT)
            || (!(((uintptr_t)src | (uintptr_t)dst) & 3) && (uintptr_t)dst - (uintptr_t)src >= 16)) {
            u32 words = control & DMA_32BIT ? count : count >> 1;
            count = control & DMA_32BIT ? 0 : count & 1;
            if ((uintptr_t)dst - (uintptr_t)src >= 16) {
                for (; words >= 4; words -= 4, src += 4, dst += 4) {
                    u32 a = src[0], b = src[1], c = src[2], d = src[3];
                    dst[0] = a; dst[1] = b; dst[2] = c; dst[3] = d;
                }
            }
            while (words--) *dst++ = *src++;
        }
        src16 = (const u16 *)src;
        dst16 = (u16 *)dst;
        while (count--) *dst16++ = *src16++;
    }
    dma->control &= ~DMA_ENABLE;
    return TRUE;
}
#endif

#ifdef DmaSet
#undef DmaSet
#endif
void DmaSet(int dmaNum, const void *src, void *dest, u32 control)
{
    if ((unsigned)dmaNum >= DMA_COUNT) {
#if PLATFORM_PCFX
        extern volatile unsigned errors;
        errors |= 0x200;
#else
        fprintf(stderr, "DmaSet with invalid DMA number: dmaNum=%d, src=%p, dest=%p, control=%d\n", dmaNum, src, dest, control);
#endif
        return;
    }

#if !USE_NEW_DMA
    // Regular GBA order
    (&REG_DMA0SAD)[dmaNum * 3] = (uintptr_t)src;
    (&REG_DMA0DAD)[dmaNum * 3] = (uintptr_t)dest;
    (&REG_DMA0CNT)[dmaNum * 3] = (size_t)control;
#else
    // "64 bit" order
    (&REG_DMA0SAD)[dmaNum] = (uintptr_t)src;
    (&REG_DMA0DAD)[dmaNum] = (uintptr_t)dest;
    (&REG_DMA0CNT)[dmaNum] = (size_t)control;
#endif

    struct DMATransfer *dma = &DMAList[dmaNum];
    dma->src = src;
    dma->dst = dest;
    dma->size = control & 0x1ffff;
    dma->control = control >> 16;

    // printf("\nDMA%d: S:%p %p -> %p\n", dmaNum, src, dest, dest + dma->size);
#if PLATFORM_PCFX
    if (RunImmediateDMA(dma)) return;
#endif

    RunDMAs(DMA_NOW);
}

void DmaStop(int dmaNum)
{
#if !USE_NEW_DMA
    (&REG_DMA0CNT)[dmaNum * 3] &= ~((DMA_ENABLE | DMA_START_MASK | DMA_DREQ_ON | DMA_REPEAT) << 16);
#else
    (&REG_DMA0CNT)[dmaNum] &= ~((DMA_ENABLE | DMA_START_MASK | DMA_DREQ_ON | DMA_REPEAT) << 16);
#endif

    struct DMATransfer *dma = &DMAList[dmaNum];
    dma->control &= ~(DMA_ENABLE | DMA_START_MASK | DMA_DREQ_ON | DMA_REPEAT);
}

void DmaWait(int dmaNum)
{
    vu32 *ctrlRegs = (vu32 *)&REG_DMA0CNT;
#if !USE_NEW_DMA
    while (ctrlRegs[dmaNum * 3] & (DMA_ENABLE << 16))
        ;
#else
    while (ctrlRegs[dmaNum] & (DMA_ENABLE << 16))
        ;
#endif
}
