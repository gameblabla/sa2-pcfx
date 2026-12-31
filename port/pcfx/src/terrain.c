#include "global.h"
#include "game/sa2/stage/spawn_positions.h"
#include "game/sa2/stage/tilemap_table.h"
#include "game/globals.h"
#include "constants/zones.h"
#include "constants/sa2/tilemaps.h"
#include "game/shared/stage/terrain_collision.h"

#ifdef PCFX_DISC
extern u8 level_start[];
const u16 *act_metatiles(void) { return (const u16 *)gRefCollision->metatiles; }
const u16 *act_grid(int layer) { return gRefCollision->map[layer]; }
void bind_act(unsigned index)
{
    // The ring hunt follows the story's maps. It counts as zone 1 act 1.
    unsigned level = index < 24 ? LEVEL_INDEX(index / 3, index % 3) : 0;
    const Tilemap *const *headers = (const Tilemap *const *)(level_start + 4);
    // Every load reuses the same addresses. Retire the previous aliases.
    for (unsigned i = 0; i < NUM_LEVEL_IDS; i++)
        gCollisionTable[i] = NULL;
    for (unsigned i = 0; i < TM_EMPTY_93; i++)
        gTilemaps[i] = NULL;
    gCurrentLevel = level;
    gRefCollision = gCollisionTable[level] = *(const Collision *const *)level_start;
    for (unsigned i = 0; i < 3; i++)
        gTilemaps[TM_LEVEL_METATILES_0(level) + i] = headers[i];
    gTilemapsRef = (Tilemap **)gTilemaps;
}
#define ACTIVE_COLLISION gCollisionTable[gCurrentLevel]
#else
extern const Collision CollHeader_zone_1_act_1_fg;
#define ACTIVE_COLLISION (&CollHeader_zone_1_act_1_fg)
#define gCurrentLevel 0
#endif

void act_spawn(int *x, int *y)
{
    gRefCollision = ACTIVE_COLLISION;
    *x = gSpawnPositions[gCurrentLevel][0];
    *y = gSpawnPositions[gCurrentLevel][1];
    // The metatile cache holds only coordinate quotients and remainders.
    // It remains valid across restarts without a GBA DMA reset.
}

int leaf_solid(int layer, int x, int y, int ignore_platforms)
{
    if ((unsigned)x >= gRefCollision->pxWidth || (unsigned)y >= gRefCollision->pxHeight)
        return 0;
    int h = sub_801EC3C(y, x, layer | (ignore_platforms ? 0x80 : 0));
    if (h == 0 || h == 8)
        return h == 8;
    return h > 0 ? (y & 7) >= h : (y & 7) < h + 8;
}

#ifdef PCFX_DISC
#include "core.h"
#include "flags.h"
#include "sprite.h"
#include "game/shared/stage/player.h"
#include "game/shared/stage/camera.h"
#include "game/shared/stage/stage.h"
#include "constants/sa2/move_states.h"
#include "play.h"
#include "platform/pcfx/tiles.h"
#include "platform/pcfx/link.h"
#include "game/sa2/save.h"
#include "game/sa2/stage/player_controls.h"

#include "task.h"

unsigned PcfxBossFlashMask;
extern u8 PcfxPauseQuit;
void PcfxStartSelectedAct(void)
{
    TasksDestroyAll();
    PcfxBossFlashMask = 0;
    // A new game sets the lives. Course Select keeps them between zones.
    if (!gNumLives) gNumLives = 3;
    struct ButtonConfig *buttons = &LOADED_SAVE->buttonConfig;
    SetPlayerControls(buttons->jump, buttons->attack, buttons->trick);
    GameStageStart();
}

void PcfxStopTasks(void)
{
    PcfxLinkStop();
    TasksDestroyAll();
    PAUSE_BACKGROUNDS_QUEUE();
    gBgSpritesCount = 0;
    PAUSE_GRAPHICS_QUEUE();
    gFlags &= ~(FLAGS_PAUSE_GAME | FLAGS_EXECUTE_HBLANK_COPY);
    gStageFlags = 0;
    PcfxBossFlashMask = 0;
}

int PcfxDemoRunning(void) { return !!(gStageFlags & STAGE_FLAG__DEMO_RUNNING); }

void PcfxStartAct(unsigned level)
{
    gCurrentLevel = level;
    PcfxBossFlashMask = 0;
    gNumLives = 3;
    struct ButtonConfig *buttons = &LOADED_SAVE->buttonConfig;
    SetPlayerControls(buttons->jump, buttons->attack, buttons->trick);
    GameStageStart();
}

// Same teardown stage_results.c performs before a rescue cutscene.
void PcfxStartCutscene(unsigned group)
{
    extern void CreateCharacterUnlockCutScene(u8 zone);
    TasksDestroyAll();
    PAUSE_BACKGROUNDS_QUEUE();
    gBgSpritesCount = 0;
    PAUSE_GRAPHICS_QUEUE();
    CreateCharacterUnlockCutScene(group);
}

// Emulator checks jump to screens that normally need a finished stage.
void PcfxStartScene(unsigned scene)
{
    extern void CreateSpecialStage(s16, s16);
    extern void CreateFinalEndingFallCutScene(void);
    extern void CreateFinalEndingLandingCutScene(void);
    extern void CreateExtraEndingFallCutScene(void);
    extern void CreateCreditsCutScene(u8, u8, u8);
    extern void CreateCreditsEndCutScene(u8);
    extern void CreateMissingChaosEmaraldsCutScene(void);
    extern void CreateGameOverScreen(u32);
    extern void CreateTitleScreenAndSkipIntro(void);
    extern u16 CreateStageResults(u32, u16, u8);
    if ((scene & 15) == 9) { // Results over the running stage
        CreateStageResults(gCourseTime, 50, 3);
        return;
    }
    TasksDestroyAll();
    PAUSE_BACKGROUNDS_QUEUE();
    gBgSpritesCount = 0;
    PAUSE_GRAPHICS_QUEUE();
    switch (scene & 15) {
        case 0: gCurrentLevel = (scene >> 4) * 4; CreateSpecialStage(-1, -1); break;
        case 1: CreateFinalEndingFallCutScene(); break;
        case 2: CreateFinalEndingLandingCutScene(); break;
        case 3: CreateExtraEndingFallCutScene(); break;
        case 4: CreateCreditsCutScene(scene >> 4, 0, 0); break;
        case 5: CreateCreditsEndCutScene(scene >> 4); break;
        case 6: CreateMissingChaosEmaraldsCutScene(); break;
        case 7: CreateGameOverScreen(1); break;
        case 8: CreateTitleScreenAndSkipIntro(); break;
    }
}

void PcfxReadBlend(unsigned *control, unsigned *alpha, unsigned *brightness)
{
    *control = gBldRegs.bldCnt;
    *alpha = gBldRegs.bldAlpha;
    *brightness = gBldRegs.bldY;
}

typedef struct {
    unsigned dispcnt;
    int scroll[3][2];
} SceneRegs;

void PcfxReadScene(SceneRegs *regs)
{
    regs->dispcnt = gDispCnt;
    for (int i = 0; i < 3; i++) {
        regs->scroll[i][0] = gBgScrollRegs[i][0];
        regs->scroll[i][1] = gBgScrollRegs[i][1];
    }
}

unsigned PcfxSelectedCharacter(void)
{
    return (unsigned)gSelectedCharacter < NUM_CHARACTERS ? (unsigned)gSelectedCharacter : 0u;
}

static void read_pose(StageView *view, const Player *p, unsigned tile)
{
    view->x = I(p->qWorldX);
    view->y = I(p->qWorldY);
    view->vx = p->qSpeedAirX;
    view->vy = p->qSpeedAirY;
    view->dead = !!(p->moveState & MOVESTATE_DEAD);
    view->grounded = !(p->moveState & MOVESTATE_IN_AIR);
    view->left = !!(p->moveState & MOVESTATE_FACING_LEFT);
    // Source poses face left. Affine movement clears the ordinary flip flags.
    const PlayerSpriteInfo *body = p->spriteInfoBody;
    unsigned flags = body ? body->s.frameFlags : SPRITE_FLAG_MASK_ROT_SCALE_ENABLE;
    view->obj_prio = (int)((flags & SPRITE_FLAG_MASK_PRIORITY) >> SPRITE_FLAG_SHIFT_PRIORITY);
    view->rot_scale = !!(flags & SPRITE_FLAG_MASK_ROT_SCALE_ENABLE);
    view->rotation = (view->rot_scale && body) ? ((body->transform.rotation >> 2) & 255) : 0;
    view->matrix = flags & SPRITE_FLAG_MASK_ROT_SCALE;
    if (view->rot_scale) {
        if (body) {
            view->flip_x = body->transform.qScaleX < 0;
            view->flip_y = body->transform.qScaleY < 0;
        } else {
            view->flip_x = !view->left;
            view->flip_y = !!GRAVITY_IS_INVERTED;
        }
    } else {
        view->flip_x = !!(flags & SPRITE_FLAG_MASK_X_FLIP);
        view->flip_y = !!(flags & SPRITE_FLAG_MASK_Y_FLIP);
    }
    const SpriteOffset *dims = body ? body->s.dimensions : NULL;
    view->frame_h = 0;
    if (dims && dims != (void *)-1) {
        // DisplaySprite already resolved camera, global offsets, flips and
        // TransformSprite's affine pivot. The packed pose uses bottom center.
        const OamData *oam = (const OamData *)OAM;
        for (int i = 0; i < 128; i++) {
            if (oam[i].split.affineMode == 2 || oam[i].split.tileNum != tile) continue;
            view->frame_h = dims->height;
            view->anchor_x = oam[i].split.x + dims->width / 2;
            view->anchor_y = oam[i].split.y + dims->height;
            break;
        }
        view->flip_x ^= dims->flip & 1;
        view->flip_y ^= (dims->flip >> 1) & 1;
    }
    view->keys = PcfxTileKeys + BG_VRAM_SIZE / 32 + tile;
}

void PcfxReadStage(StageView *view)
{
    read_pose(view, &gPlayer, 0);
    view->ticks = gStageTime;
    view->count = gRingCount;
    view->camera_x = gCamera.x;
    view->camera_y = gCamera.y;
    view->bg0_x = gBgScrollRegs[0][0];
    view->bg0_y = gBgScrollRegs[0][1];
    view->bg3_x = gBgScrollRegs[3][0];
    view->bg3_y = gBgScrollRegs[3][1];
    view->level = gCurrentLevel;
    view->character = gSelectedCharacter;
    view->zone7_bg = gPlayer.unk99[15];
    // ClearOamBufferDma() runs before PcfxReadStage(), clearing FLAGS_EXECUTE_HBLANK_COPY
    // and swapping Primary <-> Secondary. Read the pre-VBlank flag and freshly-written buffer.
    view->hblank_active = !!(gFlagsPreVBlank & FLAGS_EXECUTE_HBLANK_COPY);
    view->hblank_offsets = (const u16 *)gBgOffsetsHBlankSecondary;
    extern const u8 gUnknown_080D5B50[];
    view->course_time = gCourseTime;
    view->cloud_shifts = gUnknown_080D5B50;
    view->boss_flash_mask = PcfxBossFlashMask;
    view->pause_quit = PcfxPauseQuit;
    extern const u8 *pcfx_ring_data;
    view->rings = pcfx_ring_data;
    view->oam = OAM;
    view->matrices = PcfxMatrixPose;
    view->pivots = PcfxMatrixPivot;
}
#endif
