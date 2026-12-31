#include <pcfx/types.h>
#include <pcfx/king.h>
#include <pcfx/tetsu.h>
#include "input.h"
#include "wait_frame.h"
#include "world.h"
#include "actors.h"
#include "screens.h"
#include "../../../include/platform/pcfx/console.h"
#include "../../../include/platform/pcfx/link.h"
#include "tilemaps.h"

// The act object descriptions from offset 8192 are the largest user (15292 bytes).
static u8 screen_bank[23*1024] __attribute__((aligned(4)));
static u8 player_dir[PLAYER_DIR_SECTORS * 2048] __attribute__((aligned(4)));
static const u16 *cloud_map, *cloud_tiles;
static unsigned cloud_bytes, panel_bytes;
static const u16 *panel;
unsigned PcfxIntroFrame;
static int stage_brightness, stage_blackout, fade_ready;
static unsigned race_dark; // Black over the two-player screens, 0 to 16
static unsigned screen_fade_shown; // Last fade written to the palettes
static StageView player;
int PcfxLocal;
#ifdef PCFX_TEST_SWAP_PADS
#define RACE_PAD(id) (1 - (id)) // The emulator script drives only one pad.
#elif defined PCFX_TEST_ONE_PAD
#define RACE_PAD(id) 0 // And it can play for both.
#else
#define RACE_PAD(id) (id)
#endif
unsigned PcfxChoices[2];
static int camera, paused, in_title;

#ifdef PCFX_TEST_STATS
volatile int test_warp[2];
#endif

static int stage_active(void);
int PcfxStageSuspended(unsigned keys)
{
    if (!stage_active() || PcfxDemoRunning()) return 0;
    if (PcfxLocal) return 0;
    // SELECT opens the camera inspector. RUN belongs to the game outside it.
    // Picking another act there leaves it frozen until RUN.
    int frozen = camera || paused;
    if (keys & KEY_SELECT) {
        camera = !frozen;
        paused = 0;
    }
    if (frozen && (keys & KEY_START)) paused ^= 1;
    return frozen || camera;
}
static unsigned terrain_bytes, scenery_bytes;
static const u16 *colors, *sky, *scenery;

volatile unsigned fields, errors, held, pressed;
volatile struct { unsigned tick; Controls state; } pad_trace[32];
volatile unsigned pad_count;

static void put(unsigned address, unsigned value)
{
    king_set_kram_write(address, 1);
    king_kram_write(value);
}

static void put_run(unsigned address, int step, const u16 *data, int count)
{
    king_set_kram_write(address, step);
    king_kram_stream();
    while (count--) king_kram_put(*data++);
}

static void upload(unsigned addr, const u16 *data, unsigned bytes)
{
    unsigned count = bytes / 2;
    king_set_kram_write(addr, 1);
    king_kram_stream();
    for (unsigned i = 0; i < count; i++)
        king_kram_put(data[i]);
}

static void install_stage_fetch(void)
{
    static u16 code[] = {
        KING_CODE_BG1_BATCG_0, KING_CODE_BG1_BATCG_1,
        KING_CODE_BG2_BATCG_0, KING_CODE_BG2_BATCG_1,
        KING_CODE_NOP, KING_CODE_NOP, KING_CODE_BG1_BAT_0, KING_CODE_BG2_BAT_0,
        KING_CODE_BG0_BATCG_0, KING_CODE_BG0_BATCG_1,
        KING_CODE_BG3_BATCG_0, KING_CODE_BG3_BATCG_1,
        KING_CODE_NOP, KING_CODE_NOP, KING_CODE_BG0_BAT_0, KING_CODE_BG3_BAT_0
    };
    king_write_microprogram(code,0,16);
}

static const unsigned layer_bat[] = {0x20000, 0, 4096, 0x21000};
static const unsigned layer_cg[] = {0x22000, 0x2000, 0x2000, 0x2a000};

// BG0 alone has a sub screen, and it is what KING repeats outside the main one
// (C6272: REG.16). Without a size and an address of its own the console shows
// nothing there, while emulators repeat the main screen.
static void place_bg0(king_bgsize size, unsigned bat, unsigned cg)
{
    king_set_bg_size(KING_BG0, size, size, size, size);
    king_set_bat_cg_addr(KING_BG0, bat >> 10, cg >> 10);
    king_set_bat_cg_addr(KING_BG0SUB, bat >> 10, cg >> 10);
}

// The title's water and the intro panel move planes to their own tiles.
static void place_layers(void)
{
    static const king_bg layers[] = {KING_BG0, KING_BG1, KING_BG2, KING_BG3};
    place_bg0(KING_BGSIZE_512, layer_bat[0], layer_cg[0]);
    for (int i=0; i<4; i++) {
        if (i) {
            king_set_bg_size(layers[i],KING_BGSIZE_512,KING_BGSIZE_512,0,0);
            king_set_bat_cg_addr(layers[i],layer_bat[i]>>10,layer_cg[i]>>10);
        }
        king_set_scroll(layers[i],0,0);
    }
}

static COLD void display(void)
{
    king_init();
    king_set_kram_mode(1);
    king_set_kram_pages(1,0,0,0);
    king_disable_microprogram();
    for (unsigned i=0; i<4; i++)
        put(((i&2)<<30) | ((i&1)<<17), 0x5310+i);
    for (unsigned i=0; i<4; i++) {
        king_set_kram_read(((i&2)<<30) | ((i&1)<<17), 1);
        if (king_kram_read() != 0x5310+i) errors |= 1<<i;
    }
    tetsu_init();
    init_actors();
    tetsu_set_priorities(6,4,2,5,3,1,7);
    tetsu_set_king_palette(0,0,0,0);
    upload(layer_cg[0], cloud_tiles, cloud_bytes);
    for (int i=0; i<4096; i++) {
        put(layer_bat[0]+i, cloud_map[(i/64%30)*32+(i&31)]);

    }
    place_layers();
    int mode = KING_BGMODE_BAT | KING_BGMODE_16_PAL;
    king_set_bg_mode(mode,mode,mode,mode);
    king_set_bg_prio(2,4,3,1,0);
    // KING register 0x16 enables endless scrolling per plane. Without it
    // the visible area beyond the circular BAT edge becomes transparent.
    gfx_king_reg_(0x16, 0x0f);
    install_stage_fetch();
    king_enable_microprogram();
    tetsu_set_video_mode(TETSU_LINES_262,0,TETSU_DOTCLOCK_5MHz,
                         TETSU_COLORS_16,TETSU_COLORS_16,1,1,1,1,1,1,0);
}

#include <eris/cd.h>
#include "lbas.h"
#ifndef BINARY_LBA_PLAYER_BIN
#define BINARY_LBA_PLAYER_BIN 0
#endif
#ifndef BINARY_LBA_GRAPHICS_BIN
#define BINARY_LBA_GRAPHICS_BIN 0
#endif
#ifndef BINARY_LBA_LEVEL_BIN
#define BINARY_LBA_LEVEL_BIN 0
#endif
#ifndef BINARY_LBA_SCREENS_BIN
#define BINARY_LBA_SCREENS_BIN 0
#endif
extern u8 level_start[], graphics_start[], graphics_end[];



void bind_act(unsigned index);

static int load_bank(unsigned lba, u8 *start, u8 *end);
#ifdef PCFX_TEST_CHIP
static int stage_active(void);
volatile unsigned stage_reads; // Disc reads that took the raster effects from a running stage
#endif
#include "stage_bank.h"
#include "occlusion.h"
#include "effects.h"
#include "objects.h"
#include "audio.h"


void PcfxSpecialStageExit(void);
void PcfxCutsceneExit(void);
void PcfxSceneExit(void);

static COLD int load_player(unsigned ch)
{
    if (ch >= 5) ch = 0;
    select_player_layout(ch);
    unsigned sector = BINARY_LBA_PLAYER_BIN + active_layout[0];
    unsigned total_sectors = active_layout[1];
    unsigned dir_sectors = active_layout[2];
    unsigned total_frames = active_layout[3];
    unsigned fixed = active_layout[4];
    if (dir_sectors > sizeof player_dir / 2048) return 0;
    u8 *directory = player_dir;
    if (!load_bank(sector, directory, directory + dir_sectors * 2048)) return 0;
    player_frames = (const u16 *)directory;
    player_pieces = player_frames + 2 * (total_frames + 1);
    unsigned piece_count = player_frames[2 * total_frames + 1];
    player_rot_dir = player_pieces + piece_count;
    sector += dir_sectors;
    unsigned bytes = fixed * 128;
    if (!load_bank(sector, level_start, level_start + bytes)) return 0;
    vdc_set_vram_write(VDC0, VDC0_PLAYER * 64);
    vdc_vram_stream(VDC0);
    for (unsigned i = 0; i < bytes / 2; i++)
        vdc_vram_put(VDC0, ((const u16 *)level_start)[i]);
    sector += bytes / 2048;
    // KING increments within a 128K-word half-page.
    unsigned remaining = total_sectors - (sector - (BINARY_LBA_PLAYER_BIN + active_layout[0]));
    for (unsigned half = 0; remaining; half++) {
        unsigned count = remaining > 128 ? 128 : remaining;
        if (!load_bank(sector, level_start, level_start + count * 2048)) return 0;
        upload(0x80000000u + half * 0x20000, (const u16 *)level_start, count * 2048);
        sector += count;
        remaining -= count;
    }
    loaded_character = (int)ch;
    return 1;
}

// Retire both SATs before reusing menu or level pattern memory. A task
// may change screens while its caller still has a VDC write stream open.
static int pending_title_valid;
static unsigned screen_generation;
static int menu_pending;

// Menu colors before any fade. The sprite half is sprite_pal.
static u16 menu_pal[256];
static void screen_fade(const u16 *base, int locked);
static void fade_commit(void);

static void reveal_menu(u16 backdrop)
{
    if (!menu_pending) return;
    menu_pending = 0;
    menu_pal[0] = backdrop;
    screen_fade_shown = ~0u;
    screen_fade(menu_pal, 0);
    game_screen_wait_frame();
    fade_commit();
    king_enable_microprogram();
}

// The chips keep showing their last sprite table until a blank copies a new
// one, so turning sprites off is not enough to forget the old screen.
static void blank_sprites(void)
{
    vdc_layers[VDC0] = vdc_layers[VDC1] = VDC_CR_SB;
    for (int chip = 0; chip < 2; chip++) {
        vdc_setreg(chip ? VDC1 : VDC0, VDC_REG_CR, 0);
        vdc_set_vram_write(chip ? VDC1 : VDC0, 0xff00);
        vdc_vram_stream(chip ? VDC1 : VDC0);
        for (int i = 0; i < 256; i++) vdc_vram_put(chip ? VDC1 : VDC0, 0);
        vdc_set_satb_address(chip ? VDC1 : VDC0, 0xff00);
        sat_shown[chip] = 0;
    }
}

static void begin_screen_load(void)
{
    audio_stop_psg(0);
    audio_forget_ready();
    audio_jingle_half = ~0u; // The next screen may take their KRAM.
    pending_title_valid = 0;
    // The new screen's colors start unfaded, whatever the last one ended on.
    stage_fade = 0;
    fade_ready = 0;
    effects_timer_stop();
    // Turning the layers off during the picture would cut it in half.
    game_screen_wait_frame();
    screen_generation++;
    arena_forget();
    menu_pending = 1;
    king_disable_microprogram();
    place_layers();
    blank_sprites();
    tetsu_set_cellophane_control(0,0,0,0,0,0,0,0,0);
    tetsu_set_palette(0, 0x0088);
    sprite_begin();
}

static int load_racers(unsigned index);
static int load_race_art(void);
static int load_clouds(void);
// The name and records screens reuse the buffer the stages' clouds sit in.
static int clouds_resident;

// These have no item boxes and no water, so no jingle but the 1-Up.
static int boss_level(unsigned level) { return level >= 28 || level % 4 == 2; }

// What the music manager and the results can start before the next load.
static COLD void load_stage_songs(unsigned level, unsigned index)
{
    enum { ACT_CLEAR = 201, BOSS_CLEAR, FINAL_CLEAR, EXTRA_CLEAR, TIME_ATTACK_2, TIME_ATTACK_3 }; // 401 on
    extern u8 gGameMode[]; // An array, as it lies outside the small data
    static const u8 act[] = { ACT_CLEAR, 0 }, boss[] = { 33, BOSS_CLEAR, 0 }, boss_7[] = { 36, BOSS_CLEAR, 0 };
    static const u8 xx[] = { 37, 38, FINAL_CLEAR, 0 }, extra[] = { 28, 48, 49, EXTRA_CLEAR, 0 };
    static const u8 timed[] = { TIME_ATTACK_3, TIME_ATTACK_2, 0 };
    static const u8 timed_boss[] = { 33, TIME_ATTACK_3, TIME_ATTACK_2, 0 }, timed_boss_7[] = { 36, TIME_ATTACK_3, TIME_ATTACK_2, 0 };
    int bosses = boss_level(level), race = gGameMode[0] == 1 || gGameMode[0] == 2;
    const u8 *songs = level == 28 ? xx : level == 29 ? extra
        : !bosses ? race ? timed : act
        : level == 26 ? race ? timed_boss_7 : boss_7 : race ? timed_boss : boss;
    AudioSpace kram[] = {
        { KRAM_READY_ADDR, KRAM_READY_END },
        { overflow_end, KRAM_VDC1_OVERFLOW_ADDR + KRAM_VDC1_OVERFLOW_WORDS },
        { KRAM_JINGLE_ADDR, KRAM_JINGLE_ADDR + KRAM_JINGLE_WORDS },
    };
    audio_load_ready(songs, kram, bosses ? 3 : 2, level_start + acts[index].bytes, level_start + 0x54000);
}

COLD int PcfxPrepareStage(unsigned level)
{
    unsigned index = level - level/4;
    if (level%4 == 3 || index >= PLAYABLE_ACTS) { errors |= 0x200; return 0; }
    if (PcfxLocal && PcfxLinkMode == LINK_RING_HUNT) index = PLAYABLE_ACTS + 1;
    if (PcfxRunner) {
        // Player 2 shares what player 1 has just loaded.
        bind_act(index);
        return !errors;
    }
    unsigned ch = PcfxSelectedCharacter();
    effects_timer_stop();
    PcfxCutsceneExit();
    PcfxSpecialStageExit();
    begin_screen_load();
    PcfxSceneExit();
    PcfxIntroFrame = 200;
    stage_blackout = 0;
    stage_fade = 0;
    fade_ready = 0;
    if (!PcfxLocal && loaded_character != (int)ch) {
        resident_act = -1;
        if (!load_player(ch)) { errors |= 0x400; return 0; }
    }
    if (resident_act != (int)index) {
        resident_act = -1;
        audio_load_bank(level / 4 == 2 ? SFX_PLANT : level / 4 == 5 && chip_mode ? SFX_STAGE_LOW : SFX_STAGE);
        if (!load_objects(PcfxLocal && index > PLAYABLE_ACTS ? 0 : index)
            || (PcfxLocal && (!load_race_art() || !load_racers(index)))) { errors |= 0x400; return 0; }
    }
    if (!ensure_act(index)) {
        errors |= 0x200;
        return 0;
    }
    if (!clouds_resident && !load_clouds()) { errors |= 0x400; return 0; }
    audio_jingle_load(0, PcfxLocal || !boss_level(level));
    if (!PcfxLocal) load_stage_songs(level, index);
    // Course select can start an act without returning through title_menu.
    // Its KING program skips BG2 and its sprite palettes replace both VDCs'.
    install_stage_fetch();
    for (unsigned i = 16; !PcfxLocal && i < sizeof actor_colors / 2; i++)
        set_sprite_color(i, actor_colors[i]);
    for (unsigned i = 0; i < 16; i++)
        set_sprite_color(i, player_colors[ch * 16 + i]);
    for (unsigned i = 0; i < 16; i++)
        set_sprite_color(BOOST_PALETTE * 16 + i, PcfxLocal && PcfxChoices[0] != PcfxChoices[1]
                         ? player_colors[PcfxChoices[1] * 16 + i] : player_boost_colors[ch * 16 + i]);
    for (unsigned i = 0; i < 16; i++)
        set_sprite_color(PLAYER_FX_PALETTE * 16 + i, player_fx_colors[ch * 16 + i]);
    terrain_frame = 0;
    cached_pose = cached_comp = 65535;
    upload(0x2000, terrain_lookup + 4096, terrain_bytes);
    upload(0x2a000, scenery, scenery_bytes);
    if (!PcfxLocal) upload(0x24000, panel + 5, panel_bytes - 10); // Zone card
    stage_brightness = -1;
    upload(0x21000, sky, 8192);
    // All Leaf Forest acts share the extra cloud plane; re-upload it in case
    // Character Select reused KING BG0 before entering the stage.
    if (level / 4 == 0) {
        upload(0x22000, cloud_tiles, cloud_bytes);
        king_set_kram_write(0x20000, 1);
        king_kram_stream();
        for (int i = 0; i < 4096; i++)
            king_kram_put(cloud_map[(i / 64 % 30) * 32 + (i & 31)]);
    }
    king_set_bg_mode(0, 0, 0, 0);
    king_set_bg_prio(2, 4, 3, 1, 0);
    tetsu_set_priorities(6, 5, 2, 4, 3, 1, 7);
    invalidate_world();
    king_enable_microprogram();
    return 1;
}

static int load_bank(unsigned lba, u8 *start, u8 *end)
{
    unsigned bytes = (unsigned)end - (unsigned)start;
    int ok;
#ifdef PCFX_TEST_CHIP
    extern signed char gCurrentLevel[];
    // Every fourth ID is the way to course select, which starts faded out.
    if (raster_running && stage_active() && gCurrentLevel[0] % 4 != 3) stage_reads++;
#endif
    effects_timer_stop(); // The BIOS polls KING's SCSI side.
    audio_stop_psg(0);
    pe_soundbox_hush();
    if (audio_cdda_ok) eris_cdda_before_read();
    ok = eris_cd_read(lba, start, bytes) == bytes;
    if (audio_cdda_ok) eris_cdda_notify_cd_read();
    return ok;
}

static COLD int load_screen(unsigned id)
{
    if (id >= sizeof screens / sizeof screens[0]) return 0;
    unsigned bytes = screens[id].bytes;
    if (bytes < 544 || bytes > sizeof screen_bank || (bytes & 2047)) return 0;
    clouds_resident = 0;
    if (!load_bank(BINARY_LBA_SCREENS_BIN + screens[id].sector,
                   screen_bank, screen_bank+bytes)) return 0;
    unsigned w = read32(screen_bank), h = read32(screen_bank+4);
    unsigned depth = read32(screen_bank+8), size = read32(screen_bank+12);
    return w && h && w <= 128 && h <= 128 && (depth == 4 || depth == 8)
        && size && size <= bytes-544 && w*h*2 <= bytes-544-size;
}

static COLD int load_clouds(void)
{
    if (!load_screen(TM_STAGE_1_BG_0_COPY) || read32(screen_bank) != 32
        || read32(screen_bank+4) != 30 || read32(screen_bank+8) != 4) return 0;
    if (screens[TM_STAGE_1_BG_0_COPY].bytes > 8192) return 0;
    cloud_bytes = read32(screen_bank+12);
    cloud_map = (const u16 *)(screen_bank+544);
    cloud_tiles = cloud_map+32*30;
    panel_bytes = read32(screen_bank+28);
    if (panel_bytes <= 2058 || cloud_bytes + 2464 + panel_bytes > screens[TM_STAGE_1_BG_0_COPY].bytes) return 0;
    panel = cloud_tiles + cloud_bytes/2;
    clouds_resident = 1;
    return 1;
}

extern void EngineInit(void);
extern unsigned PcfxInitGameState(void);
extern void LoadCompletedSaveGame(void);
extern void run_game_frame(unsigned *, unsigned *, unsigned *);
extern int take_reset_request(void);
extern void PcfxRunDemo(void);
extern void PcfxStopTasks(void);
extern void CreateNewProfileScreen(void);

void wait_pcfx_field(void);
#ifdef PCFX_TEST_CAMPAIGN
volatile unsigned campaign_count, campaign_mask;
static unsigned campaign_ticks;
unsigned pcfx_keys(void)
{
    if (campaign_count && (!stage_active() || campaign_ticks > 230))
        return fields & 8 ? KEY_A : 0;
    return translate_pad(contrlr_pad_read(0));
}
#else
unsigned pcfx_keys(void)
{
    return translate_pad(contrlr_pad_read(PcfxLocal ? RACE_PAD(PcfxRunner) : 0));
}
#endif

static int boot_loading;
#include "title.h"
#include "charsel.h"
#include "coursesel.h"
#include "menus.h"
#include "cutscene.h"
#include "scene.h"
#include "special.h"

static int stage_active(void);
static void stage_screen_fade(void);
void wait_pcfx_field(void)
{
    if (scene_active) {
        scene_prepare();
        screen_fade(scene_pal, 0);
    } else if (stage_active())
        stage_screen_fade();
    else if (cutscene_active)
        cutscene_fade();
    else if (menu_screen()) {
        if (!menu_pending) screen_fade(menu_pal, 0);
    }
    else if (in_title && pending_title_valid && pending_title_fade_valid)
        fade_prepare(pending_title_bldCnt, pending_title_bldAlpha, pending_title_bldY);
#ifdef PCFX_TEST_STATS
    tick_lines = (raster_fields - tick_field) * 263 + (unsigned)raster_line();
#endif
    // Palettes may only change in the blank.
    if (stage_active() && !fade_ready && tick_is_late()) return;
    game_screen_wait_frame();
    tick_begins();
}

static int stage_active(void)
{
    return !in_title && !title_request && !cutscene_active && !coursesel_active && !charsel_active
        && !special_active && !scene_active && !menu_active;
}

static void stage_background(unsigned frame);
#include "race.h"

static void start_from_title(void)
{
    int demo = start_game == START_DEMO;
    start_game = START_NONE;
    if (PcfxLocal && !race_menus()) {
        title_request = 3;
        return;
    }
    if (PcfxLocal) race_begin();
    else if (demo) PcfxRunDemo();
    else PcfxStartSelectedAct();
}

// The intro controller can jump straight to 200 on skip. Restore the
// complete stage palette and cloud addresses even when the fade is skipped.
static void stage_background(unsigned frame)
{
    int brightness = frame < 150 ? 0 : frame < 166 ? (int)frame - 150 : 16;
    if (brightness == stage_brightness) return;
    int mode = KING_BGMODE_BAT | KING_BGMODE_16_PAL;
    // Swapping planes in the picture would show one with the other's tiles.
    int reveal = brightness && stage_brightness <= 0;
    if (!brightness || reveal) game_screen_wait_frame();
    if (!brightness) {
        tetsu_set_palette(1, 0x0088);
        tetsu_set_palette(2, panel[PcfxSelectedCharacter()]);
        place_bg0(KING_BGSIZE_256, 0x24000, 0x24400);
        king_set_scroll(KING_BG0, 0, 0);
        king_set_bg_mode(mode, 0, 0, 0);
    } else {
        if (reveal) {
            // The planes get their scroll in the next blank, so they start black.
            for (unsigned i = 0; i < 256; i++) fade_pal[i] = 0x0088;
            fade_ready = 256;
            fade_commit();
            place_bg0(KING_BGSIZE_512, 0x20000, 0x22000);
            king_set_bg_mode(player.level / 4 == 0 ? mode : 0, mode, mode, mode);
        }
        // Writing them now would leave dots at the top of the picture.
        for (unsigned i = 0; i < 256; i++)
            fade_pal[i] = stage_faded(blend_yuv(0x0088, colors[i], brightness));
        fade_ready = 256;
    }
    stage_brightness = brightness;
}

// Game Over clears the background colors.
void PcfxStageBlackout(void) { stage_blackout = 1; }

// Whole-screen fades: deaths, results, act changes and endings.
static void screen_fade(const u16 *base, int locked)
{
    unsigned control, alpha, y;
    PcfxReadBlend(&control, &alpha, &y);
    unsigned effect = (control >> 6) & 3;
    y &= 31;
    unsigned key = 0;
    if (PcfxLocal) key = race_dark; // One player's effect must not fade both views.
    else if (!locked && effect >= 2 && (control & 0x3f) == 0x3f && y)
        key = (y > 16 ? 16 : y) | (effect == 2 ? 32 : 0);
    key |= base ? 0 : 64;
    if (key == screen_fade_shown) return;
    screen_fade_shown = key;
    stage_fade = key & 63;
    for (unsigned i = 0; i < 256; i++) fade_pal[i] = stage_faded(base ? base[i] : 0x0088);
    for (unsigned i = 0; i < 256; i++) fade_pal[256 + i] = stage_faded(sprite_pal[i]);
    if (scene_active) fade_pal[SCENE_BLACK] = 0x0088;
    fade_ready = 512;
}

static void stage_screen_fade(void)
{
    if (stage_brightness != 16) {
        // The intro owns the palette and restores it.
        screen_fade_shown = 0;
        stage_fade = 0;
        return;
    }
    screen_fade(stage_blackout ? 0 : colors, PcfxIntroFrame < 200);
}

extern int PcfxCardAvailable(void *work);
extern void PcfxSelectCard(int use_card);

// Draw a boot choice into KRAM. It shows once a plane and the colors point at it.
static COLD void upload_boot_screen(const u16 *screen, unsigned size, unsigned bat, unsigned cg)
{
    const u16 *map = screen + BOOT_COLORS;
    for (unsigned y = 0; y < 30; y++) upload(bat + y*64, map + y*32, 64);
    upload(cg, map + 960, size - (BOOT_COLORS + 960)*2);
}

// The storage choice is on BG0 and the music choice on BG1.
static COLD void show_boot_screen(const u16 *pal, unsigned plane)
{
    int mode = KING_BGMODE_BAT | KING_BGMODE_16_PAL;
    game_screen_wait_frame();
    for (unsigned i = 0; i < BOOT_COLORS; i++) tetsu_set_palette(i, pal[i]);
    king_set_bg_mode(plane ? 0 : mode, plane ? mode : 0, 0, 0);
}

// Returns whether the player picked the lower row.
static COLD unsigned boot_choice(const u16 *pal, unsigned *last)
{
    unsigned row = 0;
    for (;;) {
        game_screen_wait_frame();
        unsigned keys = translate_pad(contrlr_pad_read(0));
        unsigned hit = keys & ~*last;
        *last = keys;
        if (hit & (KEY_UP | KEY_DOWN)) {
            row ^= 1;
            // The two bars trade their yellow and blue palettes.
            for (unsigned i = 0; i < 32; i++)
                tetsu_set_palette(BOOT_ROW_BANK*16 + i, pal[BOOT_ROW_BANK*16 + (i ^ row*16)]);
        }
        if (hit & (KEY_A | KEY_START)) return row;
    }
}

// Both screens are read and drawn before they are needed, so that the choice
// of music follows the choice of storage without a blank.
static COLD int select_boot_options(void)
{
    _Static_assert(STORAGE_SECTOR < MUSIC_SECTOR, "one read covers both boot screens");
    // The first level bank is still free for BIOS scratch and the menus.
    int card_present = PcfxCardAvailable(level_start);
    unsigned first = (MUSIC_SECTOR - STORAGE_SECTOR) * 2048;
    unsigned bytes = first + ((MUSIC_BYTES + 2047) & ~2047);
    king_disable_microprogram();
    if (!load_bank(BINARY_LBA_MENUS_BIN + STORAGE_SECTOR, level_start, level_start + bytes)) return 0;
    const u16 *storage = (const u16 *)level_start;
    const u16 *music = (const u16 *)(level_start + first);
    upload_boot_screen(music, MUSIC_BYTES, layer_bat[1], layer_cg[1]);
    if (card_present) upload_boot_screen(storage, STORAGE_BYTES, layer_bat[0], layer_cg[0]);
    show_boot_screen(card_present ? storage : music, !card_present);
    king_enable_microprogram();

    unsigned last = KEY_A | KEY_START;
    if (card_present) {
        unsigned card = boot_choice(storage, &last);
        show_boot_screen(music, 1);
        PcfxSelectCard(card);
    }
    chip_mode = boot_choice(music, &last);
#ifdef PCFX_TEST_CHIP
    chip_mode = 1;
#endif
    king_disable_microprogram();
    return 1;
}

// Stays up through the drive's start-up and the opening's reads, until the
// opening's first picture takes over. Those reads and the title chiptune's
// samples fill nearly all of page 0: this lives in BG2's map, which the title
// leaves alone, with the patterns behind the 960 cells that show.
static COLD void show_loading(void)
{
    enum { BAT = KRAM_BG2_BAT_ADDR, CG = BAT + 0x400 };
    _Static_assert(CG - BAT >= 960 && CG + LOADING_BYTES/2 - (LOADING_COLORS + 960)
                   <= BAT + KRAM_BG2_BAT_WORDS, "loading screen outgrew BG2's map");
    if (!load_bank(BINARY_LBA_MENUS_BIN + LOADING_SECTOR, level_start,
                   level_start + ((LOADING_BYTES + 2047) & ~2047))) return;
    const u16 *pal = (const u16 *)level_start;
    const u16 *map = pal + LOADING_COLORS;
    game_screen_wait_frame();
    for (unsigned i = 0; i < LOADING_COLORS; i++) tetsu_set_palette(i, pal[i]);
    for (unsigned y = 0; y < 30; y++) upload(BAT + y*32, map + y*32, 64);
    upload(CG, map + 960, LOADING_BYTES - (LOADING_COLORS + 960)*2);
    king_set_bg_size(KING_BG2, KING_BGSIZE_256, KING_BGSIZE_256, 0, 0);
    king_set_bat_cg_addr(KING_BG2, BAT >> 10, CG >> 10);
    king_set_scroll(KING_BG2, 0, 0);
    static u16 code[16] = {
        KING_CODE_BG2_BATCG_0, KING_CODE_BG2_BATCG_1, KING_CODE_NOP, KING_CODE_NOP,
        KING_CODE_NOP, KING_CODE_NOP, KING_CODE_BG2_BAT_0, KING_CODE_NOP,
        KING_CODE_NOP, KING_CODE_NOP, KING_CODE_NOP, KING_CODE_NOP,
        KING_CODE_NOP, KING_CODE_NOP, KING_CODE_NOP, KING_CODE_NOP
    };
    king_write_microprogram(code, 0, 16);
    king_set_bg_mode(0, 0, KING_BGMODE_BAT | KING_BGMODE_16_PAL, 0);
    king_enable_microprogram();
    boot_loading = 1;
}

int main(void)
{
    Controls state = {0};
    EngineInit();
    if (!load_clouds()
        || !load_bank(BINARY_LBA_GRAPHICS_BIN, graphics_start, graphics_end)) {
        errors = 0x100;
        return 1;
    }
    display();
    contrlr_pad_init(0);
    contrlr_pad_init(1);
    if (!select_boot_options()) { errors = 0x10000; return 1; }
    show_loading();
    unsigned has_profile = PcfxInitGameState();
#ifdef PCFX_TEST_UNLOCK
    has_profile = 1;
    LoadCompletedSaveGame();
#endif
    audio_init();
#ifdef PCFX_TEST_SFX
    audio_load_bank(SFX_STAGE);
    for (;;) {
        game_screen_wait_frame();
        audio_pump();
        fields++;
        switch (fields) {
        case 20: PcfxAudioTrigger(116); break;
        case 80: case 140: case 235: case 247: PcfxAudioTrigger(102); break;
        case 220: PcfxAudioTrigger(109); break;
        case 280: PcfxAudioStop(109); break;
        case 320: PcfxAudioTrigger(110); break;
        case 400: case 460: case 520: case 580: PcfxAudioTrigger(208 + (fields - 400) / 60); break;
        }
    }
#endif
#ifdef PCFX_TEST_LEVEL
#ifdef PCFX_TEST_CHARACTER
    extern signed char gSelectedCharacter[];
    gSelectedCharacter[0] = PCFX_TEST_CHARACTER;
#endif
    // Emulator checks boot straight into one level ID.
    PcfxStartAct(PCFX_TEST_LEVEL);
#elif defined PCFX_TEST_RACE
    // Or into a match: a level ID, or -1 for the ring hunt.
    PcfxLocal = 1;
    PcfxChoices[0] = PCFX_TEST_RACERS / 5;
    PcfxChoices[1] = PCFX_TEST_RACERS % 5;
    race_level = PCFX_TEST_RACE < 0 ? 0 : PCFX_TEST_RACE;
    PcfxLinkMode = PCFX_TEST_RACE < 0 ? LINK_RING_HUNT : LINK_ZONE_RACE;
    race_begin();
#else
    if (!has_profile) {
        // As on the GBA without a save: language, then name. The name
        // screen's way out asks for the title.
        boot_loading = 0;
        audio_load_bank(SFX_MENU);
        CreateNewProfileScreen();
    } else {
        if (!title_menu(&state, 0)) { errors |= 0x800; return 1; }
        /* Preserve gSelectedCharacter, gCurrentLevel, gGameMode, and LOADED_SAVE
         * selected in the title / character select flow. */
        start_from_title();
    }
#endif
    if (errors) return 1;
    for (;;) {
#ifdef PCFX_TEST_CUTSCENE
        if (fields == 300) PcfxStartCutscene(PCFX_TEST_CUTSCENE);
#endif
#ifdef PCFX_TEST_SCENE
        // The buttons held at this point pick the scene.
        if (fields == 300) {
            PcfxStartScene(pcfx_keys());
            camera = paused = 0;
            PcfxIntroFrame = 200;
        }
#endif
        // Menu branches can continue before the gameplay renderer runs.
        audio_pump();
        fields++;
        if (title_request) {
            // Quit, game over, a finished demo or the credits.
            int entry = title_request - 1;
            title_request = 0;
            camera = paused = 0;
            PcfxStopTasks();
            PcfxLocal = 0;
            menu_active = 0;
            PcfxCutsceneExit();
            PcfxSpecialStageExit();
            begin_screen_load();
            PcfxSceneExit();
            resident_act = -1;
            if (!title_menu(&state, entry)) { errors |= 0x800; return 1; }
            start_from_title();
            if (errors) return 1;
            continue;
        }
        // The first profile's screens, which run outside title_menu.
        if (menu_active) {
            unsigned generation = screen_generation;
            menus_begin_frame();
            run_game_frame(&state.held, &state.pressed, &state.released);
            if (generation == screen_generation) menus_end_frame();
            // Time Attack's lobby starts the next run.
            if (start_game) {
                start_game = 0;
                menu_active = 0;
                PcfxStartSelectedAct();
            }
            continue;
        }
        if (coursesel_active) {
            effects_timer_stop();
            unsigned generation = screen_generation;
            coursesel_begin_frame();
            run_game_frame(&state.held, &state.pressed, &state.released);
            if (generation == screen_generation) coursesel_end_frame();
            if (start_game) {
                start_game = 0;
                coursesel_active = 0;
                PcfxStartSelectedAct();
            }
            continue;
        }
        if (cutscene_active) {
            run_game_frame(&state.held, &state.pressed, &state.released);
            continue;
        }
        if (scene_active) {
            run_game_frame(&state.held, &state.pressed, &state.released);
            if (scene_active && !title_request) scene_draw(&player);
            continue;
        }
        if (charsel_active) {
            effects_timer_stop();
            unsigned generation = screen_generation;
            charsel_begin_frame();
            run_game_frame(&state.held, &state.pressed, &state.released);
            if (generation == screen_generation) charsel_end_frame();
            if (start_game) {
                start_game = 0;
                charsel_active = 0;
                PcfxStartSelectedAct();
            }
            continue;
        }
        if (PcfxLocal) {
            race_frame();
            continue;
        }
        run_game_frame(&state.held, &state.pressed, &state.released);
        if (menu_screen() || cutscene_active || scene_active || title_request) continue;
#ifdef PCFX_TEST_STATS
        if (test_warp[0]) {
            // An emulator check moved the player: world position in pixels.
            extern int gPlayer[], gCamera[];
            gPlayer[2] = test_warp[0] << 8;
            gPlayer[3] = test_warp[1] << 8;
            gCamera[0] = test_warp[0] - WIDTH / 2;
            gCamera[1] = test_warp[1] - HEIGHT / 2;
            test_warp[0] = 0;
        }
#endif
#ifdef PCFX_TEST_CAMPAIGN
        // Exercise the real results, save, unlock, course and ending tasks.
        // Only the act clear itself is simulated.
        if (resident_act >= 0 && resident_act < PLAYABLE_ACTS) {
            unsigned bit = 1u << resident_act;
            if (!(campaign_mask & bit)) {
                campaign_mask |= bit;
                campaign_count++;
                campaign_ticks = 0;
            }
    #ifdef PCFX_TEST_CHIP
            // What a boss tells the music manager, for its second song and XX's third.
            extern u8 gMusicManagerState[];
            if (campaign_ticks == 120 && boss_level(player.level) && player.level != 29)
                gMusicManagerState[1] = player.level == 28 ? 0x12 : 0x11;
            if (campaign_ticks == 170 && player.level == 28) gMusicManagerState[1] = 0x13;
#endif
            if (++campaign_ticks == 230) PcfxStartScene(9);
        }
#endif
        state.paused = paused;
        int reset = take_reset_request();
        int swap = paused && (state.pressed & (KEY_UP | KEY_DOWN));
        if (reset || swap || (camera && (state.pressed & KEY_L))) {
            int step = swap ? ((state.pressed & KEY_DOWN) ? 1 : -1) : 0;
            unsigned next = reset ? 0 : (resident_act + step + PLAYABLE_ACTS) % PLAYABLE_ACTS;
            king_disable_microprogram();
            EngineInit();
            PcfxInitGameState();
            PcfxStartAct(next + next/3);
            if (errors) return 1;
            camera = 0;
            if (reset) paused = 0;
            king_enable_microprogram();
        }
        PcfxReadStage(&player);
        if (camera) pan(&state, MAX_X, MAX_Y);
        else {
            state.x = clamp(player.camera_x, MAX_X);
            state.y = clamp(player.camera_y, MAX_Y);
        }
        held = state.held;
        pressed = state.pressed;
        if ((state.pressed || state.released) && pad_count < 32) {
            pad_trace[pad_count].tick = fields;
            pad_trace[pad_count].state = state;
            pad_count++;
        }
        int x = state.x, y = state.y;
        const u16 *frame = terrain_update(player.ticks);
        if (frame) upload(0x2000 + animation[0]*16, frame, animation[1]);
        update(x,y);
        // The inspector can freeze an act before its intro has faded it in.
        stage_background(camera || paused ? 200 : PcfxIntroFrame);
        unsigned player_end = VDC0_PLAYER + active_layout[4] + 2 * active_layout[5]
            + (active_layout[12] ? 8 : 0);
        if (!stage_brightness || player.level == 29) {
            // No pose is streamed during an intro or while Super Sonic flies.
            // Lend its slots to the icon row or the final boss.
            cached_pose = cached_comp = 65535;
            player_end = VDC0_PLAYER + active_layout[4];
        }
        arena_begin(player_end, fields & 1);
        if (!stage_brightness) {
            effects_timer_stop();
            sprite_begin();
            hud_clear();
            oam_scan(&player, 0, 0);
            draw_objects(&player, camera, x, y);
            continue;
        }
        // The pattern banks alternate, so the last frame has to be on screen first.
        raster_wait_shown();
        draw(&player, &state, camera);
        present_scroll(&player, x, y);
        draw_objects(&player, camera, x, y);
        raster_pending = 1;
    }
}
