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
    unsigned level = LEVEL_INDEX(index / 3, index % 3);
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
#include "trig.h"
#include "game/shared/stage/player.h"
#include "game/shared/stage/camera.h"
#include "game/shared/stage/stage.h"
#include "constants/sa2/move_states.h"
#include "play.h"
#include "platform/pcfx/tiles.h"
#include "game/sa2/save.h"
#include "game/sa2/stage/player_controls.h"

#include "task.h"

void PcfxStartSelectedAct(void)
{
    TasksDestroyAll();
    gNumLives = 3;
    struct ButtonConfig *buttons = &LOADED_SAVE->buttonConfig;
    SetPlayerControls(buttons->jump, buttons->attack, buttons->trick);
    GameStageStart();
}

void PcfxStartAct(unsigned level)
{
    gCurrentLevel = level;
    gNumLives = 3;
    struct ButtonConfig *buttons = &LOADED_SAVE->buttonConfig;
    SetPlayerControls(buttons->jump, buttons->attack, buttons->trick);
    GameStageStart();
}

unsigned PcfxSelectedCharacter(void)
{
    return (unsigned)gSelectedCharacter < NUM_CHARACTERS ? (unsigned)gSelectedCharacter : 0u;
}

void PcfxReadStage(StageView *view)
{
    view->x = I(gPlayer.qWorldX);
    view->y = I(gPlayer.qWorldY);
    view->vx = gPlayer.qSpeedAirX;
    view->vy = gPlayer.qSpeedAirY;
    view->grounded = !(gPlayer.moveState & MOVESTATE_IN_AIR);
    view->left = !!(gPlayer.moveState & MOVESTATE_FACING_LEFT);
    // Source poses face left. Affine movement clears the ordinary flip flags.
    const PlayerSpriteInfo *body = gPlayer.spriteInfoBody;
    unsigned flags = body ? body->s.frameFlags : SPRITE_FLAG_MASK_ROT_SCALE_ENABLE;
    view->rot_scale = !!(flags & SPRITE_FLAG_MASK_ROT_SCALE_ENABLE);
    view->rotation = (view->rot_scale && body) ? ((body->transform.rotation >> 2) & 255) : 0;
    if (view->rot_scale) {
        if (body) {
            view->flip_x = body->transform.qScaleX < 0;
            view->flip_y = body->transform.qScaleY < 0;
        } else {
            view->flip_x = !view->left;
            view->flip_y = !!GRAVITY_IS_INVERTED;
        }
        // Match MACRO_8024B10_PSI_UPDATE: qScaleX < 0 shifts transform.x by -1.
        if (view->flip_x)
            view->x--;
    } else {
        view->flip_x = !!(flags & SPRITE_FLAG_MASK_X_FLIP);
        view->flip_y = !!(flags & SPRITE_FLAG_MASK_Y_FLIP);
        // Match Player display: facing left shifts s->x by +1.
        if (!view->flip_x)
            view->x++;
    }
    const SpriteOffset *dims = body ? body->s.dimensions : NULL;
    view->anchor_x = view->anchor_y = 0;
    view->frame_h = 0;
    if (dims && dims != (void *)-1) {
        view->frame_h = dims->height;
        if (view->rot_scale && view->rotation) {
            // Match exact offline rotation count: 8 angles for Cream/Tails, 16 for Sonic/Knuckles/Amy.
            int is_8 = (gSelectedCharacter == CHARACTER_CREAM || gSelectedCharacter == CHARACTER_TAILS);
            int qrot = is_8 ? ((((view->rotation + 16) >> 5) & 7) << 7)
                            : ((((view->rotation + 8) >> 4) & 15) << 6);
            int ca = COS_24_8(qrot);
            int sa = SIN_24_8(qrot);
            int r4 = view->flip_x ? (dims->width - dims->offsetX) : dims->offsetX;
            int r3 = view->flip_y ? (dims->height - dims->offsetY) : dims->offsetY;
            int px = r4 - dims->width / 2;
            int py = r3 - dims->height / 2;
            int rx = (ca * px - sa * py) >> 8;
            int ry = (sa * px + ca * py) >> 8;
            view->anchor_x = -rx;
            view->anchor_y = dims->height / 2 - ry;
        } else {
            // Packed pieces are relative to bottom center, before mirroring.
            view->anchor_x = dims->width / 2 - dims->offsetX;
            view->anchor_y = view->flip_y ? dims->offsetY : (dims->height - dims->offsetY);
            if (view->flip_x) view->anchor_x = -view->anchor_x;
        }
        view->flip_x ^= dims->flip & 1;
        view->flip_y ^= (dims->flip >> 1) & 1;
    }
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
    view->obj_prio = (int)((flags & SPRITE_FLAG_MASK_PRIORITY) >> SPRITE_FLAG_SHIFT_PRIORITY);
    view->zone7_bg = gPlayer.unk99[15];
    view->hblank_active = !!(gFlags & FLAGS_EXECUTE_HBLANK_COPY);
    view->hblank_offsets = (const u16 *)gBgOffsetsHBlankPrimary;
    extern const u8 *pcfx_ring_data;
    view->rings = pcfx_ring_data;
    view->oam = OAM;
    view->keys = PcfxTileKeys + BG_VRAM_SIZE / 32;
}
#endif
