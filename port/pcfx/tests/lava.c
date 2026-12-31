/* Hot Crater scrolls only the lines the port shows. They must match SA2's. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "core.h"
#include "flags.h"
#define StageBgUpdate_Zone2Acts12 port_lava
#include "game/sa2/stage/backgrounds/zone_2.inc.c"
#undef StageBgUpdate_Zone2Acts12
#undef PLATFORM_PCFX
#define PLATFORM_PCFX 0
#define StageBgUpdate_Zone2Acts12 gba_lava
#include "game/sa2/stage/backgrounds/zone_2.inc.c"

Player gPlayer;
u8 gSpecialRingCount, gGameMode, gHBlankCopySize;
s16 gBgScrollRegs[4][2];
u32 gFlags, gStageTime;
u8 REG_BASE[0x400];
void *gHBlankCopyTarget, *gBgOffsetsHBlankPrimary;

int main(void)
{
    static u16 port[DISPLAY_HEIGHT * 2 + 8], gba[DISPLAY_HEIGHT * 2 + 8];
    unsigned haze = 0;
    gGameMode = GAME_MODE_SINGLE_PLAYER;
    for (int y = 0; y < 4400; y += 7) {
        for (int k = 0; k < 24; k++) {
            int x = (y * 131 + k * 977) % 20000;
            gStageTime = (u32)(y * 17 + k * 389);
            memset(port, 0xaa, sizeof port);
            memset(gba, 0xaa, sizeof gba);
            gBgOffsetsHBlankPrimary = (void *)port;
            port_lava(x, y);
            gBgOffsetsHBlankPrimary = (void *)gba;
            gba_lava(x, y);
            for (int line = 0; line < DISPLAY_HEIGHT - 1; line += 2) {
                assert(port[line * 2] == gba[line * 2] && port[line * 2 + 1] == gba[line * 2 + 1]);
                haze += line && gba[line * 2 + 1] != gba[1];
            }
        }
    }
    assert(haze > 100000);
    puts("Hot Crater haze matches SA2 on every shown line");
    return 0;
}
