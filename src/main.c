#include "core.h"
#include "game/game.h"

void AgbMain(void)
{
    EngineInit();
    GameInit();
#if PLATFORM_PCFX
    for (;;)
#endif
        EngineMainLoop();
}
