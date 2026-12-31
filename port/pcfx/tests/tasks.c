#include <assert.h>
#include <string.h>
#include "global.h"
#include "task.h"

#include "core.h"

static ALIGNED(8) u8 heap[TASK_HEAP_SIZE];
u8 (*PcfxIwramHeap)[TASK_HEAP_SIZE] = &heap;

int main(void)
{
    struct IwramNode *root = (void *)gIwramHeap;
    root->state = sizeof(gIwramHeap);
    assert(!IwramMalloc(0) && !IwramMalloc(65535));
    for (unsigned round = 0; round < 128; round++) {
        unsigned char *blocks[64];
        for (int i = 0; i < 64; i++) {
            int n = (i+round)%127+1;
            blocks[i] = IwramMalloc(n);
            assert(blocks[i] && (uintptr_t)blocks[i] % sizeof(void *) == 0);
            for (int j = 0; j < n; j++) assert(!blocks[i][j]);
            memset(blocks[i], i+1, n);
        }
        for (int j = 0; j < 64; j++) {
            int i = j*13%64;
            for (unsigned k = 0; k < (i+round)%127+1; k++) assert(blocks[i][k] == i+1);
            IwramFree(blocks[i]);
        }
        assert(!root->next && root->state == sizeof(gIwramHeap));
    }
}
