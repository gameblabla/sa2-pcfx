#if PLATFORM_PCFX
#include "global.h"
#include "core.h"
#include "task.h"
#include "flags.h"
#include "malloc_vram.h"
#include "multi_sio.h"
#include "game/globals.h"
#include "game/sa2/save.h"
#include "game/shared/stage/camera.h"
#include "game/shared/stage/mp_player.h"
#include "game/shared/stage/player.h"
#include "game/shared/stage/stage.h"
#include "constants/sa2/move_states.h"
#include "constants/zones.h"
#include "constants/sa2/songs.h"
#include "lib/m4a/m4a.h"
#include "game/sa2/stage/race_progress.h"
#include "platform/pcfx/console.h"
#include "platform/pcfx/link.h"
#include "platform/pcfx/tiles.h"

// A player's opponent map. See port/pcfx/resident.ld for the variables.
extern unsigned console_start[], console_end[];

enum { STATE_BYTES = 0x1000, POSE_BYTES = 0x7000 };
typedef struct {
    u8 iwram[TASK_HEAP_SIZE] ALIGNED(8);
    Task tasks[MAX_TASK_NUM];
    Task *taskPtrs[MAX_TASK_NUM];
    u16 vramHeap[OBJ_VRAM_TOTAL_SIZE / VRAM_HEAP_SEGMENT_SIZE];
    unsigned keys[VRAM_SIZE / 32];
} Bank;

// The second console borrows the part of the logical VRAM that no act writes:
// object tiles live on the VDCs, and only their keys are kept in RAM.
typedef struct {
    Bank bank;
    unsigned state[STATE_BYTES / 4];
    u8 poses[POSE_BYTES];
} SecondConsole;
#define SECOND ((SecondConsole *)(VRAM + 0xC000))
_Static_assert(0xC000 + sizeof(SecondConsole) <= VRAM_SIZE, "the second console does not fit");

static PCFX_SHARED Bank firstBank;
Task (*PcfxTasks)[MAX_TASK_NUM] = &firstBank.tasks;
Task *(*PcfxTaskPtrs)[MAX_TASK_NUM] = &firstBank.taskPtrs;
u8 (*PcfxIwramHeap)[TASK_HEAP_SIZE] = &firstBank.iwram;
u16 (*PcfxVramHeap)[OBJ_VRAM_TOTAL_SIZE / VRAM_HEAP_SEGMENT_SIZE] = &firstBank.vramHeap;
unsigned (*PcfxKeys)[VRAM_SIZE / 32] = &firstBank.keys;

PCFX_SHARED unsigned PcfxRunner;
PCFX_SHARED int PcfxLinkMode, PcfxMatchOver;
static PCFX_SHARED int linked;
static PCFX_SHARED union MultiSioData cable[2], sent[2];

extern unsigned PcfxChoices[2];
extern void PcfxConsoleExec(void);
extern void PcfxConsolePresent(void);

static void PlugConsole(unsigned id)
{
    Bank *bank = id ? &SECOND->bank : &firstBank;
    PcfxTasks = &bank->tasks;
    PcfxTaskPtrs = &bank->taskPtrs;
    PcfxIwramHeap = &bank->iwram;
    PcfxVramHeap = &bank->vramHeap;
    PcfxKeys = &bank->keys;
    PcfxRunner = id;
    SIO_MULTI_CNT->id = id;
}

// The variables of the console that is not running wait in SECOND->state.
void PcfxSelectConsole(unsigned id)
{
    if (id == PcfxRunner) return;
    unsigned *a = console_start, *b = SECOND->state;
    while (a < console_end) {
        unsigned a0 = a[0], a1 = a[1], a2 = a[2], a3 = a[3];
        unsigned b0 = b[0], b1 = b[1], b2 = b[2], b3 = b[3];
        a[0] = b0, a[1] = b1, a[2] = b2, a[3] = b3;
        b[0] = a0, b[1] = a1, b[2] = a2, b[3] = a3;
        a += 4;
        b += 4;
    }
    PlugConsole(id);
}

u8 *PcfxSecondDirectory(void) { return SECOND->poses; }

static void StartConsole(unsigned id)
{
    gSelectedCharacter = gMultiplayerCharacters[id];
    ApplyGameStageSettings();
    GameStageStart();
}

// Boot both consoles into gCurrentLevel, as the lobby does on the GBA.
int PcfxLinkStart(unsigned level)
{
    PcfxLinkStop();
    TasksDestroyAll();
    PAUSE_BACKGROUNDS_QUEUE();
    gBgSpritesCount = 0;
    PAUSE_GRAPHICS_QUEUE();
    gFlags &= ~(FLAGS_PAUSE_GAME | FLAGS_EXECUTE_HBLANK_COPY);
    gStageFlags = 0;
    if (PcfxLinkMode == LINK_RING_HUNT) {
        gGameMode = GAME_MODE_MULTI_PLAYER_COLLECT_RINGS;
        gCurrentLevel = LEVEL_INDEX(ZONE_1, ACT_1);
        PcfxChoices[0] = CHARACTER_SONIC;
        PcfxChoices[1] = CHARACTER_CREAM;
    } else {
        gGameMode = GAME_MODE_MULTI_PLAYER;
        gCurrentLevel = level;
    }
    gMultiplayerConnections = 0;
    for (unsigned i = 0; i < 2; i++) {
        MPC_FLAG_SET(i, REGISTERED);
        gMultiplayerCharacters[i] = PcfxChoices[i];
    }
    gMultiplayerPseudoRandom = gFrameCount;
    PcfxMatchOver = 0;
    // The last match may have ended in the middle of a darkness or mosaic attack.
    gBldRegs.bldCnt = gBldRegs.bldAlpha = gBldRegs.bldY = 0;
    gMosaicReg = 0;
    memset(cable, 0, sizeof cable);
    memset(sent, 0, sizeof sent);
    memset(SECOND, 0, offsetof(SecondConsole, poses));
    PlugConsole(0);
    memcpy(SECOND->state, console_start, (u8 *)console_end - (u8 *)console_start);
    linked = 1;
    StartConsole(0);
    PcfxSelectConsole(1);
    TasksInit();
    StartConsole(1);
    PcfxSelectConsole(0);
    return 1;
}

void PcfxLinkStop(void)
{
    if (!linked) return;
    PcfxSelectConsole(1);
    TasksDestroyAll();
    PcfxSelectConsole(0);
    TasksDestroyAll();
    gMultiplayerConnections = 0;
    gGameMode = GAME_MODE_SINGLE_PLAYER;
    linked = 0;
}

// Every packet takes one tick, in both directions and back to its sender.
void PcfxLinkExec(unsigned id)
{
    PcfxSelectConsole(id);
    if (!id) {
        memcpy(cable, sent, sizeof cable);
        gFrameCount++; // The match clock
        m4aSoundMain(); // Tells SA2 which songs are over
    }
    gMultiSioRecv[0] = cable[0];
    gMultiSioRecv[1] = cable[1];
    gMultiSioStatusFlags = MULTI_SIO_RECV_ID0 | MULTI_SIO_RECV_ID1;
    PcfxConsoleExec();
    sent[id] = gMultiSioSend;
}

void PcfxLinkCheer(void)
{
    PcfxSelectConsole(0);
    m4aSongNumStart(MUS_VS_SUCCESS);
}

unsigned PcfxLinkProgress(int x) { return (unsigned)(x * GetCourseStepSize(gCurrentLevel)) >> 16; }

void PcfxLinkPresent(unsigned id, LinkView *view)
{
    PcfxConsolePresent();
    view->x = I(gPlayer.qWorldX);
    view->y = I(gPlayer.qWorldY);
    view->camera_x = gCamera.x;
    view->camera_y = gCamera.y;
    view->rings = gRingCount;
    view->rank = gMultiplayerRanks[id];
    view->time = gCourseTime;
    // The spreading darkness of an attack, or the mosaic from a "?" box
    view->veil = (gMosaicReg & 15) ? 1 + (gMosaicReg & 15) / 6 : gBldRegs.bldCnt == 0x3FBF && gBldRegs.bldY ? gBldRegs.bldY / 6 + 1 : 0;
    view->bg3_x = gBgScrollRegs[3][0];
    view->bg3_y = gBgScrollRegs[3][1];
    view->zone7_bg = gPlayer.unk99[15];
    view->other_x = view->x;
    view->other_y = view->y;
    view->body_x = view->x;
    view->body_y = view->y;
    if (gMultiplayerPlayerTasks[id]) {
        const MultiplayerPlayer *own = TASK_DATA(gMultiplayerPlayerTasks[id]);
        view->body_x = own->pos.x;
        view->body_y = own->pos.y;
    }
    if (gMultiplayerPlayerTasks[id ^ 1]) {
        const MultiplayerPlayer *other = TASK_DATA(gMultiplayerPlayerTasks[id ^ 1]);
        view->other_x = other->pos.x;
        view->other_y = other->pos.y;
        view->other_tile = ((u8 *)other->s.graphics.dest - OBJ_VRAM0) / TILE_SIZE_4BPP;
    }
}

// Only zones that somebody has cleared are open. The first one always is.
unsigned PcfxZoneCleared(unsigned zone)
{
    unsigned best = 0;
    for (unsigned i = 0; i < NUM_CHARACTERS; i++)
        if (LOADED_SAVE->unlockedLevels[i] > best) best = LOADED_SAVE->unlockedLevels[i];
    return !zone || best >= LEVEL_INDEX(zone + 1, ACT_1);
}
#endif
