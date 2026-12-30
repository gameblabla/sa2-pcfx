#include <assert.h>
#include "global.h"
#include "lib/m4a/m4a.h"

int main(void)
{
    m4aSoundInit();
    for (unsigned i = 0; i < 507; i++) {
        unsigned player = gSongTable[i].ms;
        assert(player < 4 && gSongTable[i].header);
        m4aSongNumStart(i);
        assert(IS_ACTIVE_SONG(player, i));
        assert(!(gMPlayTable[player].info->status & MUSICPLAYER_STATUS_TRACK));
        m4aSongNumStop(i);
        assert(gMPlayTable[player].info->status & MUSICPLAYER_STATUS_PAUSE);
    }
    m4aSoundInit();
    for (unsigned i = 0; i < 4; i++) assert(!gMPlayTable[i].info->songHeader);
}
