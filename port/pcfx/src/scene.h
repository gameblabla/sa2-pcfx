#pragma once

/*
 * Endings, staff roll and unlock messages, driven by the original tasks.
 *
 * tools/scenes.py packs each scene's sprites and backgrounds into one bank.
 * GBA BG0 is the rear plane (KING BG3); BG1 and BG2 never show together and
 * share the front one (KING BG1). The art is drawn for 240x160, so an opaque
 * black frame on KING BG0 covers the rest, sprites included. Special stages fill
 * the whole picture and have no frame.
 */

#ifndef BINARY_LBA_SCENES_BIN
#define BINARY_LBA_SCENES_BIN 0
#endif

enum { SCENE_LEFT = 8, SCENE_TOP = 40 };
// Tetsu entry 256 is the transparent color of sprite palette 0. The frame
// reaches it as color 14 and never fades.
enum { SCENE_BLACK = 256, SCENE_BLACK_INDEX = 14 };

typedef struct {
    unsigned dispcnt;
    int scroll[3][2];
} SceneRegs;
extern void PcfxReadScene(SceneRegs *);

// Each plane has two maps and pattern banks, so a new picture replaces the
// old one in a single vertical blank.
static const u16 scene_bat[2][2] = { { 0x21000 >> 10, 0x24000 >> 10 }, { 0x00000 >> 10, 0x01000 >> 10 } };
static const u16 scene_cg[2] = { 0x2a000 >> 10, 0x02000 >> 10 };
enum { SCENE_CG_WORDS = 0x4000 };

static int special_pending, special_running;
static void special_commit(void);
static void special_stop(void);
static int scene_loaded = -1;
static u8 scene_buffer[2], scene_flip[2], scene_depth[2];
static int scene_mode = -1, scene_mode_next;
static SceneRegs scene_regs;
static u16 scene_pal[256];
static int scene_glow_line = -1;

static void scene_write_mode(int mode)
{
    static u16 code_two[] = {
        KING_CODE_BG1_BATCG_0, KING_CODE_BG1_BATCG_1, KING_CODE_NOP, KING_CODE_NOP,
        KING_CODE_NOP, KING_CODE_NOP, KING_CODE_BG1_BAT_0, KING_CODE_NOP,
        KING_CODE_BG0_BATCG_0, KING_CODE_BG0_BATCG_1, KING_CODE_BG3_BATCG_0, KING_CODE_BG3_BATCG_1,
        KING_CODE_NOP, KING_CODE_NOP, KING_CODE_BG0_BAT_0, KING_CODE_BG3_BAT_0
    };
    // The logo and projected floor use all four BG1 character fetches.
    static u16 code_logo[] = {
        KING_CODE_BG1_BATCG_0, KING_CODE_BG1_BATCG_1, KING_CODE_BG1_BATCG_2, KING_CODE_BG1_BATCG_3,
        KING_CODE_NOP, KING_CODE_NOP, KING_CODE_BG1_BAT_0, KING_CODE_BG1_BAT_1,
        KING_CODE_BG0_BATCG_0, KING_CODE_BG0_BATCG_1, KING_CODE_BG3_BATCG_0, KING_CODE_BG3_BATCG_1,
        KING_CODE_NOP, KING_CODE_NOP, KING_CODE_BG0_BAT_0, KING_CODE_BG3_BAT_0
    };
    const int four = KING_BGMODE_BAT | KING_BGMODE_16_PAL;
    king_disable_microprogram();
    king_write_microprogram(mode & 4 ? code_logo : code_two, 0, 16);
    king_set_bg_mode(four, mode & 4 ? KING_BGMODE_BAT | KING_BGMODE_256_PAL : mode & 2 ? four : 0,
                     0, mode & 1 ? four : 0);
    king_enable_microprogram();
}

static void scene_frame(int framed)
{
    u16 tiles[32];
    unsigned row = SCENE_BLACK_INDEX * 0x1111u;
    for (int i = 0; i < 16; i++) { tiles[i] = 0; tiles[16 + i] = row; }
    upload(0x22000, tiles, sizeof tiles);
    king_set_kram_write(0x20000, 1);
    king_kram_stream();
    for (int y = 0; y < 64; y++)
        for (int x = 0; x < 64; x++)
            king_kram_put(framed && (x < SCENE_LEFT/8 || x >= SCENE_LEFT/8 + 30
                                     || y < SCENE_TOP/8 || y >= SCENE_TOP/8 + 20));
}

COLD void PcfxSceneEnter(unsigned scene)
{
    if (scene >= sizeof scenes / sizeof scenes[0]) return;
    if (scene_active && scene_loaded == (int)scene) return;
    PcfxCutsceneExit();
    begin_screen_load();
    resident_act = resident_actors_sector = -1;
    loaded_character = -1; // Spilled sprites use the player's VDC0 room.
    scene_active = 0;
    scene_loaded = -1;
    if (scene >= SCENE_SPECIAL) audio_load_bank(SFX_STAGE);
    unsigned bytes = scenes[scene].bytes;
    if (bytes > 0x54000 || !load_bank(BINARY_LBA_SCENES_BIN + scenes[scene].sector, level_start, level_start + bytes)
        || !install_objects(level_start, scenes[scene].sprites, 1)) {
        errors |= 0x8000;
        return;
    }
    for (int i = 0; i < 256; i++) scene_pal[i] = 0x0088;
    memset(scene_buffer, 0, sizeof scene_buffer);
    memset(scene_flip, 0, sizeof scene_flip);
    memset(scene_depth, 0, sizeof scene_depth);
    scene_mode = -1;
    scene_glow_line = -1;
    int framed = scene < SCENE_SPECIAL;
    scene_frame(framed);
    king_set_bg_prio(4, 3, 2, 1, 0);
    // Frame, sprites, front plane, rear plane.
    tetsu_set_priorities(5, 4, 6, 3, 2, 1, 7);
    tetsu_set_king_palette(SCENE_BLACK - SCENE_BLACK_INDEX, 0, 0, 0);
    tetsu_set_palette(SCENE_BLACK, 0x0088);
    scene_loaded = (int)scene;
    scene_active = 1;
    object_left = framed ? SCENE_LEFT : 0;
    object_top = framed ? SCENE_TOP : 0;
    screen_fade_shown = ~0u;
    menu_pending = 0;
}

void PcfxSceneExit(void)
{
    if (!scene_active) return;
    scene_active = 0;
    scene_loaded = -1;
    resident_act = resident_actors_sector = -1;
    fade_ready = 0;
    object_left = object_top = 0;
    tetsu_set_king_palette(0, 0, 0, 0);
}

static void scene_line(unsigned line, const u16 *colors16)
{
    memcpy(scene_pal + line * 16, colors16, 32);
    screen_fade_shown = ~0u;
}

// The final ending recolors the sky when emeralds are still missing.
void PcfxSceneDusk(void) { if (scene_active) scene_line(2, scene_dusk[0]); }

// Super Sonic's glow cycles OBJ palette 3.
void PcfxSceneGlow(unsigned step)
{
    if (!scene_active || step >= sizeof scene_glow / sizeof scene_glow[0]) return;
    scene_glow_line = (int)step;
}

void PcfxSceneBackground(unsigned bg, unsigned id)
{
    if (!scene_active || bg > 2) return;
    unsigned plane = bg != 0;
    const u8 *maps = level_start + scenes[scene_loaded].sprites, *data = 0;
    for (unsigned i = 0; i < read32(maps); i++)
        if (read32(maps + 4 + i*8) == id) data = maps + read32(maps + 8 + i*8);
    if (!data) { errors |= 0x8000; return; }
    const u16 *head = (const u16 *)data;
    unsigned w = head[0], h = head[1], depth = head[2], used = head[3], size = read32(data + 8);
    const u16 *source = (const u16 *)(data + 12);
    // Only the lines this picture uses. The other plane keeps its own.
    for (unsigned i = 0; i < 16; i++) {
        if (!(used >> i & 1)) continue;
        scene_line(i, source);
        source += 16;
    }
    const u16 *map = source, *cg = map + ((w * h + 1) & ~1u);
    if (special_active && !plane) {
        scene_pal[0] = 0x0088;
        // A 256px sky repeated across the affine plane, down to the horizon.
        static const u16 clear[16];
        upload(0x6000, cg, size);
        upload(0x6000 + size/2, clear, sizeof clear);
        king_set_kram_write(0x24000, 1);
        king_kram_stream();
        for (unsigned y = 0; y < 128; y++)
            for (unsigned x = 0; x < 128; x++)
                king_kram_put(y <= 12 ? map[(y+1)*32 + (x&31)] : size/32);
        return;
    }
    if (special_active) special_stop();
    // Back buffer. 256-color characters count in units of their own size.
    unsigned next = scene_buffer[plane] ^ 1, unit = depth * 4;
    unsigned first = next * SCENE_CG_WORDS / unit, empty = first + size / (unit * 2);
    static const u16 blank[32];
    unsigned base = (scene_cg[plane] << 10) + next * SCENE_CG_WORDS;
    upload(base, cg, size);
    upload(base + size / 2, blank, unit * 2);
    king_set_kram_write(scene_bat[plane][next] << 10, 1);
    king_kram_stream();
    for (int y = 0; y < 64; y++) {
        // GBA maps repeat every 256 or 512 pixels.
        unsigned sy = (unsigned)(y - SCENE_TOP/8) & (h > 32 ? 63 : 31);
        for (int x = 0; x < 64; x++) {
            unsigned sx = (unsigned)(x - SCENE_LEFT/8) & 31;
            // The results' white card has one tile and fills the picture.
            if (special_active) sx = sy = 0;
            king_kram_put(sx < w && sy < h ? map[sy * w + sx] + first : empty);
        }
    }
    scene_buffer[plane] = next;
    scene_flip[plane] = 1;
    scene_depth[plane] = depth;
}

// Latch the registers the tasks just wrote, then apply them in the blank.
static void scene_prepare(void)
{
    PcfxReadScene(&scene_regs);
    if (special_active) {
        scene_mode_next = scene_depth[1] ? 2 : 0;
        return;
    }
    int rear = !!(scene_regs.dispcnt & 0x100), front = !!(scene_regs.dispcnt & 0x600);
    scene_mode_next = rear | front << 1 | (front && scene_depth[1] == 8 ? 4 : 0);
}

static void scene_commit(void)
{
    if (special_pending || special_running) { special_commit(); return; }
    static const king_bg planes[2] = { KING_BG3, KING_BG1 };
    for (int i = 0; i < 2; i++) {
        if (scene_flip[i])
            king_set_bat_cg_addr(planes[i], scene_bat[i][scene_buffer[i]], scene_cg[i]);
        scene_flip[i] = 0;
        const int *s = scene_regs.scroll[i ? (scene_regs.dispcnt & 0x200 ? 1 : 2) : 0];
        king_set_scroll(planes[i], s[0] & 511, s[1] & 511);
    }
    if (scene_mode != scene_mode_next) {
        scene_mode = scene_mode_next;
        scene_write_mode(scene_mode);
    }
}

static void scene_draw(StageView *view)
{
    PcfxReadStage(view);
    view->level = 0;
    view->boss_flash_mask = 0;
    if (scene_glow_line >= 0) {
        view->boss_flash_mask = 1 << 3;
        for (int i = 0; i < 16; i++)
            set_sprite_color(BOOST_PALETTE * 16 + i, scene_glow[scene_glow_line][i]);
    }
    sprite_begin();
    oam_scan(view, object_left, object_top);
    arena_begin(VDC0_PLAYER, fields & 1);
    draw_objects(view, 0, 0, 0);
}
