#include <assert.h>
#include "global.h"
#include "lib/m4a/m4a.h"

static unsigned started, stopped;
void PcfxAudioTrigger(unsigned song) { started = song; }
void PcfxAudioStop(unsigned song) { stopped = song; }

int main(void)
{
    m4aSoundInit();
    for (unsigned i = 0; i < 507; i++) {
        unsigned player = gSongTable[i].ms;
        assert(player < 4 && gSongTable[i].header);
        m4aSongNumStart(i);
        assert(started == i);
        assert(IS_ACTIVE_SONG(player, i));
        assert(!(gMPlayTable[player].info->status & MUSICPLAYER_STATUS_TRACK));
        m4aSongNumStop(i);
        assert(stopped == i);
        assert(gMPlayTable[player].info->status & MUSICPLAYER_STATUS_PAUSE);
    }
    m4aMPlayAllStop();
    assert(!stopped);
    m4aSoundInit();
    for (unsigned i = 0; i < 4; i++) assert(!gMPlayTable[i].info->songHeader);
}
