#ifndef GUARD_STAGE_MUSIC_MANAGER_H
#define GUARD_STAGE_MUSIC_MANAGER_H

#include "global.h"

void CreateStageMusicManager(void);

extern const u16 gLevelSongs[];

#if PLATFORM_PCFX
// A ring hunt keeps its own song after a jingle or an invincibility box.
#define STAGE_SONG(level) (gGameMode == GAME_MODE_MULTI_PLAYER_COLLECT_RINGS ? MUS_VS_2 : gLevelSongs[level])
#else
#define STAGE_SONG(level) gLevelSongs[level]
#endif

#endif
