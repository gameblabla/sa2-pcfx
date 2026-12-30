#include <assert.h>
#include <stdint.h>
#include "gba/types.h"
#include "gba/syscall.h"

int main(void)
{
    for (u32 n = 0; n <= 65535; n++) {
        u32 square = n*n;
        assert(Sqrt(square) == n);
        if (n) assert(Sqrt(square-1) == n-1);
    }
    assert(Sqrt(UINT32_MAX) == 65535);
    assert(ArcTan2(0, 1) == 0x4000 && ArcTan2(-1, 0) == 0x8000);
    u32 src[8] = { 1, 2, 3, 4, 5, 6, 7, 8 }, dst[8] = { 0 };
    CpuFastSet(src, dst, 8);
    for (int i = 0; i < 8; i++) assert(dst[i] == src[i]);
    CpuSet(src, dst, CPU_SET_32BIT | CPU_SET_SRC_FIXED | 8);
    for (int i = 0; i < 8; i++) assert(dst[i] == 1);
}
