#include <assert.h>
#include "global.h"
#include "lib/m4a/m4a.h"
#include "constants/sa2/songs.h"

static unsigned started, stopped, playing;
int PcfxAudioPlaying(unsigned song) { return playing == song; }
static int cd; // A triggered song plays at once, as on the disc
void PcfxAudioTrigger(unsigned song) { started = song; if (cd) playing = song; }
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
    // A retry starts the same act from zero. Polling an active song must not seek.
    playing = 13;
    m4aSongNumStart(13);
    started = 0;
    m4aSoundMain();
    assert(gMPlayInfo_BGM.status & MUSICPLAYER_STATUS_TRACK);
    m4aSongNumStartOrContinue(13);
    m4aSongNumStartOrChange(13);
    assert(!started);
    m4aSongNumStart(13);
    assert(started == 13);
    playing = 29;
    m4aSongNumStart(29);
    m4aSoundMain();
    assert(gMPlayInfo_BGM.status & MUSICPLAYER_STATUS_TRACK);
    MPlayStop(&gMPlayInfo_BGM);
    assert(stopped == 29);
    for (unsigned id = 407; id <= 410; id += 3) {
        playing = id;
        m4aSongNumStart(id);
        assert(gMPlayInfo_BGM.status & MUSICPLAYER_STATUS_TRACK);
        playing = 0;
        m4aSoundMain();
        assert(gMPlayInfo_BGM.status == MUSICPLAYER_STATUS_PAUSE);
    }
    playing = 114;
    started = 0;
    m4aSongNumStartOrContinue(114);
    m4aSongNumStartOrChange(114);
    assert(!started);
    m4aSongNumStart(114);
    assert(started == 114);
    playing = started = 0;
    m4aSongNumStartOrContinue(114);
    assert(started == 114);
    // The ring bonus takes the CD from the stage music, which then returns.
    extern unsigned PcfxRunner;
    cd = 1;
    m4aSongNumStart(MUS_VS_2);
    PcfxRunner = 1;
    m4aSongNumStart(MUS_FANFARE);
    assert(playing == MUS_FANFARE);
    m4aSongNumStop(MUS_VS_2); // Player 2's console leaves the shared music alone.
    PcfxRunner = 0;
    m4aSoundMain();
    assert(playing == MUS_FANFARE);
    playing = 0;
    m4aSoundMain();
    assert(playing == MUS_VS_2 && gMPlayInfo_BGM.status & MUSICPLAYER_STATUS_TRACK);
    cd = 0;
    m4aMPlayAllStop();
    assert(!stopped);
    m4aSoundInit();
    for (unsigned i = 0; i < 4; i++) assert(!gMPlayTable[i].info->songHeader);
}
