#pragma once
#include "songs.h"
#include "../../../include/platform/pcfx/link.h"

/*
 * Two-player modes in split screen: one PC-FX and two pads.
 *
 * The decomp runs its link game once per player (src/platform/pcfx/link.c).
 * This file picks the mode and draws both players' views of it: 120 lines
 * each. The icons on the line between them show how the match stands.
 */

#include "../build/race.h"
#ifndef BINARY_LBA_RACE_BIN
#define BINARY_LBA_RACE_BIN 0
#endif

enum {
    VIEW_H = HEIGHT / 2, VIEW_ROWS = VIEW_H / 8 + 3,
    SEAM_ROW = (VIEW_H - HUD_TOP) / 8 - 1, // The HUD row that ends at the seam
    HUD_LINE = HUD_FONT + 45, HUD_VEIL = HUD_FONT + 47,
    RING_HUNT_ACT = PLAYABLE_ACTS + 1
};

// VDC0 behind the shared patterns: the start of both pose banks, a cache for
// the rest of them, the arena, then the art of the split view.
enum {
    RACE_ART_BASE = VDC_MAX_PATTERNS - RACE_ART_PATTERNS,
    RACE_ARENA = RACE_ART_BASE - 128,
    RACE_CACHE = VDC0_PLAYER + 2*RACE_FIXED,
    RACE_CACHE_SLOTS = RACE_ARENA - RACE_CACHE
};
_Static_assert(RACE_CACHE_SLOTS >= 128, "too few pose slots");

static u16 pose_tags[RACE_CACHE_SLOTS], pose_used[RACE_CACHE_SLOTS];
static u8 pose_where[512];
static unsigned pose_clock, pose_hand;

// Poses that KRAM page 1 cannot hold go to what the act leaves free on page 0,
// then behind the act in RAM.
static struct { unsigned address, patterns; } pose_extents[6];
static unsigned pose_bank[2]; // First pattern of each racer past the fixed ones
static unsigned pose_have[2]; // How much of the racer's bank is in memory
static unsigned pose_core[2], pose_skip; // Music Plant's poses, left out elsewhere
// The life icons use the runners' own colors, which are in palettes 0 and
// BOOST_PALETTE. That leaves the four palettes of the others to a match.
enum { RACE_P2_FX = 3, RACE_UI_PALETTE, RACE_TRAIL_PALETTE };

static unsigned same_racer(void) { return PcfxChoices[0] == PcfxChoices[1]; }

static void bind_racer(unsigned id)
{
    if (same_racer()) id = 0;
    active_layout = player_table + 13*PcfxChoices[id];
    player_frames = (const u16 *)(id ? PcfxSecondDirectory() : player_dir);
    player_pieces = player_frames + 2 * (active_layout[3] + 1);
    player_rot_dir = player_pieces + player_frames[2 * active_layout[3] + 1];
    pose_limit = pose_have[id];
}

static int pose_in_ram(unsigned address) { return address - (unsigned)level_start < 0x54000; }

static unsigned pose_address(unsigned n)
{
    for (unsigned i = 0; i < sizeof pose_extents / sizeof *pose_extents; i++) {
        if (n < pose_extents[i].patterns) return pose_extents[i].address + n * (i == 5 ? 128 : 64);
        n -= pose_extents[i].patterns;
    }
    return 0;
}

static COLD void pose_extent(unsigned i, unsigned start, unsigned end)
{
    unsigned size = i == 5 ? 128 : 64; // Bytes in RAM, words in KRAM
    pose_extents[i].address = start;
    pose_extents[i].patterns = start < end ? (end - start) / size : 0;
}

// Pattern of a racer's bank to its place behind their fixed ones, or -1.
static int pose_place(unsigned racer, unsigned pattern)
{
    unsigned skip = pose_skip >> (16*racer) & 0xffff;
    if (pattern >= pose_have[racer]) return -1;
    if (pattern >= pose_core[racer] && skip) {
        if (pattern < pose_core[racer] + skip) return -1;
        pattern -= skip;
    }
    return (int)(pose_bank[racer] + pattern - RACE_FIXED);
}

// Every pose and quarter turn has to fit. Share the rest of the memory between
// both racers: first for the 45 degree turns, then for the finer ones.
static COLD int share_poses(unsigned index)
{
    unsigned racers = 2 - same_racer(), room = 0;
    pose_skip = 0;
    for (unsigned i = 0; i < sizeof pose_extents / sizeof *pose_extents; i++) room += pose_extents[i].patterns;
    for (unsigned id = 0; id < racers; id++) {
        const unsigned short *ends = race_poses + 4*PcfxChoices[id];
        pose_core[id] = ends[0];
        pose_have[id] = ends[1];
        unsigned skip = index / 3 != 2 ? ends[1] - ends[0] : 0;
        pose_skip |= skip << (16*id);
        unsigned need = ends[1] - skip - RACE_FIXED;
        if (need > room) return 0;
        room -= need;
    }
    for (unsigned set = 2; set < 4; set++) {
        unsigned need[2] = {0, 0};
        for (unsigned id = 0; id < racers; id++) need[id] = race_poses[4*PcfxChoices[id] + set] - pose_have[id];
        if (need[0] + need[1] > room) {
            unsigned half = room / 2;
            if (need[0] < half) need[1] = room - need[0];
            else if (need[1] < half) need[0] = room - need[1];
            else need[0] = need[1] = half;
            if (racers == 1) need[0] = room, need[1] = 0;
        }
        for (unsigned id = 0; id < racers; id++) {
            pose_have[id] += need[id];
            room -= need[id];
        }
    }
    return 1;
}

static COLD int load_racers(unsigned index)
{
    unsigned objects = read32(object_header + 12);
    unsigned overflow = objects > VDC_PATTERNS ? objects - FIXED_OBJECTS : 0;
    pose_extent(0, KRAM_PAGE1_BASE, KRAM_PAGE1_BASE + KRAM_PAGE1_WORDS);
    pose_extent(1, KRAM_TERRAIN_CG_ADDR + act_tiles[index].terrain/2, KRAM_MUSIC_ADDR);
    pose_extent(2, KRAM_BG0_CG_ADDR + (index < 3 || index == RING_HUNT_ACT ? (cloud_bytes + 1)/2 : 0), KRAM_BG3_CG_ADDR);
    pose_extent(3, KRAM_BG3_CG_ADDR + act_tiles[index].scenery/2, KRAM_VDC1_OVERFLOW_ADDR);
    pose_extent(4, KRAM_VDC1_OVERFLOW_ADDR + overflow*64, KRAM_PAGE0_WORDS);
    pose_extent(5, (unsigned)level_start + acts[index].bytes, (unsigned)level_start + 0x54000);
    memset(pose_tags, 255, sizeof pose_tags);
    memset(pose_used, 0, sizeof pose_used);
    pose_clock = 2;
    pose_hand = 0;
    resident_act = loaded_character = -1;
    if (!share_poses(index)) return 0;
    // CD reads stop short of the poses that stay in RAM.
    unsigned most = acts[index].bytes / 128;
    if (most > 2048) most = 2048;
    pose_bank[0] = pose_bank[1] = 0;
    for (unsigned id = 0; id < 2 - same_racer(); id++) {
        const unsigned *layout = player_table + 13*PcfxChoices[id];
        unsigned sector = BINARY_LBA_PLAYER_BIN + layout[0];
        u8 *dir = id ? PcfxSecondDirectory() : player_dir;
        if (id && layout[2] > 14) return 0; // POSE_BYTES in link.c
        if (!load_bank(sector, dir, dir + layout[2]*2048)) return 0;
        sector += layout[2];
        for (unsigned first = 0; first < pose_have[id];) {
            unsigned part = (pose_have[id] - first + 15) & ~15u;
            if (part > most) part = most;
            if (!load_bank(sector, level_start, level_start + part*128)) return 0;
            const u16 *source = (const u16 *)level_start;
            unsigned i = 0;
            if (!first) {
                vdc_set_vram_write(VDC0, (VDC0_PLAYER + id*RACE_FIXED)*64);
                vdc_vram_stream(VDC0);
                for (; i < RACE_FIXED*64; i++) vdc_vram_put(VDC0, source[i]);
                i = RACE_FIXED;
            }
            for (; i < part; i++) {
                int place = pose_place(id, first + i);
                if (place < 0) continue;
                if (!id) pose_bank[1] = (unsigned)place + 1;
                unsigned address = pose_address((unsigned)place);
                if (!address) return 0; // share_poses() has made room.
                if (pose_in_ram(address)) memcpy((void *)address, source + i*64, 128);
                else upload(address, source + i*64, 128);
            }
            sector += part/16;
            first += part;
        }
    }
    return 1;
}

// The place of a pose pattern on VDC0, or -1.
static int race_pattern(unsigned racer, unsigned pattern)
{
    if (same_racer()) racer = 0;
    if (pattern < RACE_FIXED) return VDC0_PLAYER + racer*RACE_FIXED + pattern;
    unsigned tag = racer << 13 | pattern;
    u8 *where = pose_where + ((tag ^ (tag >> 9)) & 511);
    unsigned slot = *where;
    if (slot >= RACE_CACHE_SLOTS || pose_tags[slot] != tag)
        for (slot = 0; slot < RACE_CACHE_SLOTS && pose_tags[slot] != tag; slot++) {}
    if (slot == RACE_CACHE_SLOTS) {
        int place = pose_place(racer, pattern);
        if (place < 0) return -1;
        unsigned address = pose_address((unsigned)place);
        // The picture on screen still uses what the last frame asked for.
        unsigned tries = 0;
        do {
            if (++pose_hand >= RACE_CACHE_SLOTS) pose_hand = 0;
            if (++tries > RACE_CACHE_SLOTS) return -1;
        } while ((u16)(pose_clock - pose_used[pose_hand]) < 2);
        slot = pose_hand;
        pose_tags[slot] = (u16)tag;
        const u16 *source = (const u16 *)address;
        int ram = pose_in_ram(address);
        if (!ram) {
            king_set_kram_read(address, 1);
            king_kram_stream();
        }
        vdc_set_vram_write(VDC0, (RACE_CACHE + slot)*64);
        vdc_vram_stream(VDC0);
        if (ram) for (int i = 0; i < 64; i++) vdc_vram_put(VDC0, source[i]);
        else for (int i = 0; i < 64; i++) vdc_vram_put(VDC0, king_kram_get());
    }
    *where = (u8)slot;
    pose_used[slot] = (u16)pose_clock;
    return (int)(RACE_CACHE + slot);
}

/* --- Menus --- */

static const u16 *menu_map(void) { return (const u16 *)level_start + 256; }

static void menu_rows(unsigned row, unsigned source, unsigned count)
{
    upload(KRAM_BG0_BAT_ADDR + row*32, menu_map() + source*32, count*64);
}

static void menu_blank(unsigned row, unsigned count)
{
    while (count--) menu_rows(row++, RACE_BLANK, 1);
}

static unsigned race_pad(unsigned id)
{
    unsigned pad = contrlr_pad_read(RACE_PAD(id));
    return pad >> 28 == CONTRLR_TYPE_FXPAD ? translate_pad(pad) : 0;
}

extern void m4aSoundMain(void);
static unsigned race_level, race_mode;

static void draw_mode(void)
{
    for (unsigned i = 0; i < 2; i++) menu_rows(5 + 11*i, RACE_MODES + (2*i + (i == race_mode))*10, 10);
}

static void draw_zone(unsigned zone)
{
    if (!PcfxZoneCleared(zone)) menu_blank(5 + 3*zone, 3);
    else menu_rows(5 + 3*zone, RACE_ZONES + (3*zone + (race_level/4 == zone ? race_level%4 : 2))*3, 3);
}

static void draw_racer(unsigned id, int ready)
{
    menu_rows(5 + 11*id, RACE_RACERS + (10*(unsigned)ready + 5*id + PcfxChoices[id])*10, 10);
}

// One more field on the way to a black screen (16) or back to the picture (0).
static COLD void race_fade_step(const u16 *base, unsigned dark, unsigned step)
{
    if (race_dark < dark) race_dark = race_dark + step > dark ? dark : race_dark + step;
    else race_dark = race_dark < dark + step ? dark : race_dark - step;
    screen_fade(base, 1);
    game_screen_wait_frame();
    fade_commit();
}

static COLD void race_fade_field(const u16 *base, unsigned dark, unsigned step)
{
    race_fade_step(base, dark, step);
    fields++; // The CD driver's clock
    audio_pump();
}

static COLD void race_fade_out(const u16 *base, unsigned step)
{
    while (race_dark < 16) race_fade_field(base, 16, step);
}

// Player 1 picks the mode and the zone. Both pick their runner: the match goes
// on once both have confirmed it, or when the time is up.
static COLD int race_menus(void)
{
    enum { MODE, RACERS, ZONE, DONE } page = MODE;
    resident_act = resident_actors_sector = -1;
    if (!load_bank(BINARY_LBA_RACE_BIN, level_start, level_start + RACE_UI_SIZE)) {
        errors |= 0x400;
        return 0;
    }
    const u16 *pal = (const u16 *)level_start;
    const u8 *tiles = (const u8 *)(menu_map() + RACE_ROWS*32);
    race_dark = 16;
    screen_fade_shown = ~0u;
    race_fade_field(pal, 16, 0);
    king_set_bg_size(KING_BG1, KING_BGSIZE_256, KING_BGSIZE_256, 0, 0);
    king_set_bg_mode(0, KING_BGMODE_BAT | KING_BGMODE_256_PAL, 0, 0);
    // The tiles go behind the sound bank. The next act loads over them. The
    // last eight steps of KING's program fetch from that half of the page.
    king_set_bat_cg_addr(KING_BG1, KRAM_BG0_BAT_ADDR >> 10, KRAM_BG0_CG_ADDR >> 10);
    upload(KRAM_BG0_CG_ADDR, (const u16 *)tiles, (unsigned)(level_start + RACE_ART - tiles));
    if (PcfxChoices[0] == PcfxChoices[1]) PcfxChoices[1] = (PcfxChoices[0] + 2) % 5;
    race_level = 0;
    unsigned last[2] = {~0u, ~0u};
    int fresh = 1, shown = 0, ready[2] = {0, 0};
    unsigned countdown = 0; // In fields
    PcfxAudioTrigger(MUS_VS_SELECT_PAK_MODE);
    while (page != DONE) {
        if (fresh) {
            race_fade_out(pal, 2);
            static const u16 heads[] = { RACE_MODE_HEAD, RACE_COUNTDOWN + RACE_SECONDS*5, RACE_ZONE_HEAD };
            static const u16 feet[] = { RACE_MODE_FOOT, RACE_RACER_FOOT, RACE_ZONE_FOOT };
            fresh = 0;
            menu_rows(0, heads[page], 5);
            menu_rows(26, feet[page], 4);
            if (page != ZONE) menu_blank(15, 1);
            if (page == MODE) draw_mode();
            if (page == RACERS) {
                countdown = RACE_SECONDS*60;
                for (unsigned id = 0; id < 2; id++) draw_racer(id, ready[id] = 0);
            }
            if (page == ZONE)
                for (unsigned zone = 0; zone < 7; zone++) draw_zone(zone);
        }
        if (!shown) {
            static u16 fetch[] = {
                KING_CODE_NOP, KING_CODE_NOP, KING_CODE_NOP, KING_CODE_NOP,
                KING_CODE_NOP, KING_CODE_NOP, KING_CODE_NOP, KING_CODE_NOP,
                KING_CODE_BG1_BATCG_0, KING_CODE_BG1_BATCG_1,
                KING_CODE_BG1_BATCG_2, KING_CODE_BG1_BATCG_3,
                KING_CODE_NOP, KING_CODE_NOP, KING_CODE_BG1_BAT_0, KING_CODE_BG1_BAT_1
            };
            title_bg_mode = -1;
            king_disable_microprogram();
            king_write_microprogram(fetch, 0, 16);
            king_enable_microprogram();
            shown = 1;
        }
        race_fade_field(pal, 0, 2);
        unsigned tap[2];
        for (unsigned id = 0; id < 2; id++) {
            unsigned keys = race_pad(RACE_PAD(id)); // A test swaps the pads for the match only.
            tap[id] = keys & ~last[id];
            last[id] = keys;
        }
        if (page == RACERS) {
            for (unsigned id = 0; id < 2; id++) {
                int now = ready[id];
                if (tap[id] & KEY_B) {
                    if (!now) continue; // Goes back, below
                    ready[id] = 0;
                    tap[id] = 0;
                    PcfxAudioTrigger(SE_RETURN);
                } else if (!now && (tap[id] & (KEY_A | KEY_START))) {
                    ready[id] = 1;
                    PcfxAudioTrigger(SE_SELECT);
                } else if (!now && (tap[id] & (KEY_LEFT | KEY_RIGHT))) {
                    PcfxChoices[id] = (PcfxChoices[id] + (tap[id] & KEY_LEFT ? 4 : 1)) % 5;
                    PcfxAudioTrigger(SE_MENU_CURSOR_MOVE);
                } else continue;
                draw_racer(id, ready[id]);
            }
            if (--countdown % 60 == 59) menu_rows(0, RACE_COUNTDOWN + (countdown + 1)/60*5, 5);
        }
        unsigned any = tap[0] | tap[1], first = tap[0];
        if (any & KEY_B) {
            if (page == MODE) {
                PcfxAudioTrigger(SE_RETURN);
                race_fade_out(pal, 1);
                return 0;
            }
            page--;
            fresh = 1;
            PcfxAudioTrigger(SE_RETURN);
            continue;
        }
        if (page == RACERS ? (ready[0] && ready[1]) || !countdown : !!(first & (KEY_A | KEY_START))) {
            if (page != RACERS || !countdown) PcfxAudioTrigger(SE_SELECT); // A pick already made its sound.
            page = page == MODE && race_mode ? DONE : page + 1;
            fresh = 1;
            continue;
        }
        if (page == MODE && (first & (KEY_UP | KEY_DOWN))) {
            race_mode ^= 1;
            draw_mode();
            PcfxAudioTrigger(SE_MENU_CURSOR_MOVE);
        }
        if (page == ZONE && (first & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT))) {
            unsigned zone = race_level/4, old = zone;
            if (first & (KEY_LEFT | KEY_RIGHT)) race_level ^= 1;
            else do zone = (zone + (first & KEY_UP ? 6 : 1)) % 7; while (!PcfxZoneCleared(zone));
            race_level = zone*4 + race_level%4;
            draw_zone(old);
            draw_zone(zone);
            PcfxAudioTrigger(SE_MENU_CURSOR_MOVE);
        }
    }
    race_fade_out(pal, 1);
    PcfxAudioStop(0); // The loads would keep restarting the music.
    king_disable_microprogram();
    PcfxLinkMode = race_mode ? LINK_RING_HUNT : LINK_ZONE_RACE;
    if (race_mode) race_level = 0;
    return 1;
}

/* --- Match --- */

typedef struct { int x, y; } RaceLane;
static RaceLane lanes[2];
static LinkView race_views[2];
static int race_paused, race_over, race_frozen, race_cheer;
static unsigned race_last_keys, race_time;

static COLD void race_colors(void)
{
    for (unsigned i = 16; i < sizeof actor_colors / 2; i++) set_sprite_color(i, actor_colors[i]);
    const u16 *art = (const u16 *)(level_start + RACE_ART);
    for (unsigned i = 0; i < 16; i++) {
        set_sprite_color(RACE_P2_FX*16 + i, player_fx_colors[PcfxChoices[1]*16 + i]);
        set_sprite_color(RACE_UI_PALETTE*16 + i, art[i]);
        for (unsigned id = 0; id < 2; id++)
            set_sprite_color((RACE_TRAIL_PALETTE + id)*16 + i, player_boost_colors[PcfxChoices[id]*16 + i]);
    }
}

static COLD int load_race_art(void)
{
    if (!load_bank(BINARY_LBA_RACE_BIN + RACE_ART/2048, level_start + (RACE_ART & ~2047), level_start + RACE_UI_SIZE)) return 0;
    race_colors();
    const u16 *art = (const u16 *)(level_start + RACE_ART) + 16;
    vdc_set_vram_write(VDC0, RACE_ART_BASE*64);
    vdc_vram_stream(VDC0);
    for (unsigned i = 0; i < RACE_ART_PATTERNS*64; i++) vdc_vram_put(VDC0, art[i]);
    return 1;
}

static u8 veil_shown[2];

// A piece of a runner's art, resolved to a frame of their bank.
typedef struct {
    int x, y; // Its bottom center, in the world, or from the runner if attached
    u16 frame, attr;
    u8 racer, fx, fy, h, attached;
} RacePose;

// What a runner's own console alone draws: tails and ears, attack effects and
// afterimages. The other view shows them as well. All but the afterimages stay
// on the runner, whom the other view may have at another moment's place.
static RacePose race_fx[2][8];
static unsigned race_fx_count[2];
static u8 race_shown[2]; // Runners whose body is in this view. They blink after a hit.
// After a late picture, ticks for which a view leaves out the rival's afterimages
static unsigned race_busy;

static COLD void race_start(void)
{
    arena_forget();
    lanes[0].x = lanes[1].x = -2 * COLS; // Nothing is drawn yet
    race_paused = race_over = race_frozen = race_cheer = 0;
    race_fx_count[0] = race_fx_count[1] = 0;
    race_time = 0;
    race_last_keys = ~0u;
    veil_shown[0] = veil_shown[1] = 0;
    vdc_set_vram_write(VDC1, 0);
    vdc_vram_stream(VDC1);
    for (unsigned i = 0; i < 1024; i++) {
        unsigned side = i/32 - SEAM_ROW;
        vdc_vram_put(VDC1, side < 2 ? 0x2000 | (HUD_LINE + side) : HUD_FONT);
    }
    memset(hud_shown, 0, sizeof hud_shown);
}

static COLD void race_begin(void)
{
    if (!PcfxLinkStart(race_level) || errors) return;
    race_start();
    // Nothing is on screen yet. Start from black.
    race_dark = 16;
    screen_fade_shown = ~0u;
    race_fade_field(colors, 16, 0);
}

// Each player owns 32 rows of both 64x64 KING maps and uses them as a ring.
// New stripes never touch a row that is on screen.
static void race_strip(int id, int x, int y, int w, int h)
{
    while (h > 0) {
        int part = 32 - (y & 31);
        if (part > h) part = h;
        bat_row_bias = id * 32 - (y & ~31);
        strip(x, y, w, part);
        y += part;
        h -= part;
    }
    bat_row_bias = 0;
}

static __attribute__((noinline)) void race_scroll(int id, int x, int y)
{
    RaceLane *lane = &lanes[id];
    int col = x / 8 - 1, row = y / 8 - 1;
    int dx = col - lane->x, dy = row - lane->y;
    if (dx >= COLS || dx <= -COLS || dy >= VIEW_ROWS || dy <= -VIEW_ROWS)
        race_strip(id, col, row, COLS, VIEW_ROWS);
    else {
        if (dx > 0) race_strip(id, lane->x + COLS, row, dx, VIEW_ROWS);
        if (dx < 0) race_strip(id, col, row, -dx, VIEW_ROWS);
        if (dy > 0) race_strip(id, col, lane->y + VIEW_ROWS, COLS, dy);
        if (dy < 0) race_strip(id, col, row, COLS, -dy);
    }
    lane->x = col;
    lane->y = row;
    // Tell the sprite clipper which cells it can look at.
    left = col;
    top = row;
    loaded_rows = VIEW_ROWS;
    row_mask = 31;
    row_base = id * 32;
}

// A tagged band and the scenery entry that follows it, whose first field holds
// the X scroll of BG0. See raster.S.
static __attribute__((noinline)) HBlankBand *race_band(HBlankBand *band, int line, int x, int terrain, int hills_x, int hills, int far_x, int far_y)
{
    unsigned count = line + RASTER_TOP - 1;
    band[-1].count = count;
    band[0] = (HBlankBand){0x8000 | hills, x & 511, terrain & 511, count};
    band[1] = (HBlankBand){hills_x & 255, far_x & 511, far_y & 511, RASTER_END};
    return band + 2;
}

static void race_draw(const RacePose *p, int ax, int ay)
{
    bind_racer(p->racer);
    for (unsigned j = player_frames[2*p->frame+1]; j < player_frames[2*p->frame+3]; j += 2) {
        unsigned xy = player_pieces[j+1], raw = player_pieces[j];
        int dx = (int)(xy & 255) - 128, dy = (int)(xy >> 8) - 128;
        if (p->fx) dx = -dx - 16;
        if (p->fy) dy = -dy - 16 - p->h;
        int x = ax + dx, y = ay + dy;
        if (x <= -16 || x >= WIDTH || y <= view_first - 16 || y >= view_end) continue;
        int pattern = race_pattern(p->racer, raw & 0x1fffu);
        if (pattern < 0 || !sprite_queue(VDC0, x, y, (unsigned)pattern,
                p->attr | ((p->fx ^ (raw >> 13)) & 1u) << 11 | ((p->fy ^ (raw >> 14)) & 1u) << 15))
            DROP(DROP_PLAYER);
    }
}

// The way from b to a. The arena joins up with itself on every side.
static int race_distance(int a, int b, int size)
{
    int d = a - b;
    if (PcfxLinkMode != LINK_RING_HUNT) return d;
    return d > size/2 ? d - size : d < -size/2 ? d + size : d;
}
enum { ARENA_W = 1440, ARENA_H = 864 };

static __attribute__((noinline)) int race_companion_frame(unsigned rel)
{
    unsigned lo = 0, hi = active_layout[12], first = active_layout[11];
    while (lo < hi) {
        unsigned mid = (lo + hi) / 2;
        if (player_frames[2 * (first + mid)] < rel) lo = mid + 1;
        else hi = mid;
    }
    return lo < active_layout[12] && player_frames[2 * (first + lo)] == rel ? (int)(first + lo) : -1;
}

static __attribute__((noinline)) int race_lookup(unsigned racer, unsigned key, int cheese)
{
    bind_racer(racer);
    if (cheese)
        return active_layout[12] ? race_companion_frame(key - active_layout[10]) : -1;
    unsigned rel = key - active_layout[9];
    return rel <= player_frames[2 * (active_layout[6] - 1)] ? find_player_frame(rel) : -1;
}

// One runner, companion or effect frame that the engine displayed.
static __attribute__((noinline)) void race_art(const StageView *view, unsigned id, const u16 *entry, unsigned key, unsigned other_tile, int left_x, int top_y)
{
    unsigned tile = entry[4] & 1023, racer = id;
    int body = !tile || tile == other_tile;
    if (tile && tile == other_tile) racer ^= 1;
    int cheese = entry[3] == PCFX_COMPANION;
    int found = race_lookup(racer, key, cheese);
    if (found < 0 && !body && !same_racer()) {
        racer ^= 1;
        found = race_lookup(racer, key, cheese);
    }
    if (found < 0) return;
    if (body) race_shown[racer] = 1;
    unsigned frame = (unsigned)found;
    int w = 24, h = 24, cx = (short)entry[0], cy = (short)entry[1];
    unsigned fx = (entry[2] >> 11) & 1u, fy = (entry[2] >> 12) & 1u;
    if (!cheese) {
        w = PcfxFrameWidth(entry[3]);
        h = PcfxFrameHeight(entry[3]);
        cx += w/2;
        cy += h/2;
        if (entry[2] & 1u) {
            unsigned matrix = (entry[2] >> 8) & 31u, pose = view->matrices[matrix], drawn;
            fx = ((pose >> 8) ^ (entry[3] >> 12)) & 1u;
            fy = ((pose >> 9) ^ (entry[3] >> 13)) & 1u;
            frame = pose_frame(frame, pose & 255u, &fx, &fy, &drawn);
            pose_center(view, matrix, drawn, &cx, &cy);
        }
    } else {
        cx += w/2;
        cy += h/2;
        if (entry[2] & 1u) fx = fy = 0;
    }
    unsigned oam_pal = entry[4] >> 12;
    unsigned pal = cheese ? cheese_palette[0]
        : !body && oam_pal == PCFX_TRAIL_PALETTE ? RACE_TRAIL_PALETTE + racer
        : !body && (oam_pal == 4u || oam_pal == 5u) ? (racer ? RACE_P2_FX : PLAYER_FX_PALETTE)
        : racer ? BOOST_PALETTE : 0;
    unsigned attr = pal | terrain_priority(entry);
    int ax = cx, ay = cy + object_top + h - h/2;
    RacePose pose = { ax + left_x, ay - view_first + top_y, (u16)frame, (u16)attr,
                      (u8)racer, (u8)fx, (u8)fy, (u8)(cheese ? 0 : h), oam_pal != PCFX_TRAIL_PALETTE };
    // No tails or ears without their owner. SA2 blinks the two apart.
    if (body || cheese || oam_pal == PCFX_TRAIL_PALETTE || oam_pal == 4u || oam_pal == 5u || race_shown[racer])
        race_draw(&pose, ax, ay);
    if (!body && !cheese && racer == id && race_fx_count[id] < sizeof race_fx[0] / sizeof race_fx[0][0]) {
        if (pose.attached) {
            pose.x -= race_views[id].body_x;
            pose.y -= race_views[id].body_y;
        }
        race_fx[id][race_fx_count[id]++] = pose;
    }
}

static __attribute__((noinline)) void race_plate(int origin, unsigned plate, int y)
{
    for (int i = 0; i < 3; i++)
        sprite_queue(VDC0, 80 + 32*i, origin + y, RACE_ART_BASE + plate + i*2, 0x100 | RACE_UI_PALETTE);
}

static __attribute__((noinline)) void race_runners(unsigned id, const LinkView *v, int x, int y, int origin)
{
    oam_scan(&player, 0, object_top);
    sprite_front = sprite_count[VDC0];
    race_fx_count[id] = race_shown[0] = race_shown[1] = 0;
    // The local runner first, so that it wins overlaps.
    for (unsigned pass = 0; pass < 2; pass++)
        for (unsigned i = 0; i < oam_count; i++)
            if ((oam_list[i].entry[3] & (PCFX_BODY | PCFX_COMPANION)) && !(oam_list[i].entry[4] & 1023) == !pass)
                race_art(&player, id, oam_list[i].entry, oam_list[i].key, v->other_tile, x, y);
    for (unsigned i = 0; i < race_fx_count[id ^ 1]; i++) {
        const RacePose *p = &race_fx[id ^ 1][i];
        if (p->attached ? !race_shown[id ^ 1] : race_busy) continue;
        int px = p->x, py = p->y;
        if (p->attached) px += v->other_x, py += v->other_y;
        race_draw(p, v->x + race_distance(px, v->x, ARENA_W) - x, origin + v->y + race_distance(py, v->y, ARENA_H) - y);
    }
}

static void race_cursor(unsigned id, int x, int y, unsigned art, unsigned flip)
{
    sprite_queue(VDC0, x, y, RACE_ART_BASE + CURSOR_ART + id*4 + art, RACE_UI_PALETTE | flip);
}

// Points at the rival, or marks them when they are in view.
static __attribute__((noinline)) void race_cursors(unsigned id, const LinkView *v, int x, int y, int origin)
{
    int dx = race_distance(v->other_x, v->x, ARENA_W), dy = race_distance(v->other_y, v->y, ARENA_H);
    int ox = v->x + dx - x, oy = v->y + dy - y;
    if (ox >= 8 && ox < WIDTH - 8 && oy >= 0 && oy < VIEW_H) {
        int my = oy - 42;
        race_cursor(id ^ 1, ox - 8, origin + (my < 0 ? 0 : my), 3, 0);
        return;
    }
    int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
    unsigned art = ax > 2*ay ? 2 : ay > 2*ax ? 0 : 1, flip = 0;
    if (art && dx < 0) flip |= 0x0800;
    if (art < 2 && dy > 0) flip |= 0x8000;
    int cx = clamp(ox - 8, WIDTH - 24), cy = clamp(oy - 8, VIEW_H - 24);
    if (cx < 8) cx = 8;
    if (cy < 34) cy = 34; // Below the clock
    race_cursor(id ^ 1, cx, origin + cy, art, flip);
}

static void race_glyph(u16 *cell, unsigned tile)
{
    cell[0] = 0x2000 | tile;
    cell[32] = 0x2000 | (tile + 1);
}

static __attribute__((noinline)) void race_hud(unsigned id, const LinkView *v)
{
    u16 *row = hud_cells + id * 64;
    unsigned time = v->time;
    if (PcfxLinkMode == LINK_ZONE_RACE) {
        // SA2 gives the runners behind the winner another minute, for which
        // its clock jumps. Two players stop at once: keep the winning time.
        if (time - race_time <= 60) race_time = time;
        time = race_time;
    }
    unsigned seconds = time / 60, n = (unsigned)v->rings > 999 ? 999 : (unsigned)v->rings;
    if (PcfxLinkMode == LINK_RING_HUNT && (int)v->time < 0) seconds = 0;
    race_glyph(row + 14, 1 + seconds / 60 % 10 * 4);
    race_glyph(row + 15, 1 + 10*4);
    race_glyph(row + 16, 1 + seconds % 60 / 10 * 4);
    race_glyph(row + 17, 1 + seconds % 10 * 4);
    race_glyph(row + 3, 1 + n / 100 * 4);
    race_glyph(row + 4, 1 + n / 10 % 10 * 4);
    race_glyph(row + 5, 1 + n % 10 * 4);
}

// An attack hides part of a view behind blocks. It follows SA2's own mosaic.
static __attribute__((noinline)) void race_veil(unsigned id, unsigned level)
{
    if (veil_shown[id] == level) return;
    veil_shown[id] = (u8)level;
    unsigned first = id ? SEAM_ROW + 4 : 2, end = id ? SEAM_ROW + 16 : SEAM_ROW;
    vdc_set_vram_write(VDC1, first*32);
    vdc_vram_stream(VDC1);
    for (unsigned i = first*32; i < end*32; i++) vdc_vram_put(VDC1, level ? 0x2000 | (HUD_VEIL + level - 1) : HUD_FONT);
}

static __attribute__((noinline)) void race_standing(void)
{
    static const u8 icon[] = { 15, 18, 16, 17, 19 };
    // In front of the line. The leader is on top.
    unsigned hunt = PcfxLinkMode == LINK_RING_HUNT;
    int at[2];
    for (unsigned id = 0; id < 2; id++) {
        const LinkView *v = &race_views[id];
        at[id] = hunt ? 2 * v->rings : (int)PcfxLinkProgress(v->x);
        at[id] = 4 + clamp(at[id], 228);
    }
    unsigned leader = at[1] > at[0];
    for (unsigned i = 0; i < 2; i++) {
        unsigned id = leader ^ i;
        sprite_queue(VDC1, at[id], VIEW_H - 8, VDC1_SHARED_BASE + icon[PcfxChoices[id]], 0x80 | (id ? BOOST_PALETTE : 0));
    }
}

// Keep each pass independently placeable in the 1 KiB instruction cache.
static __attribute__((noinline)) HBlankBand *race_view(unsigned id, HBlankBand *band, RasterFrame *f)
{
    LinkView *v = &race_views[id];
    int origin = id ? HEIGHT - VIEW_H : 0;
    // Follow SA2's camera across. Down, keep the runner in the middle.
    int x = clamp(v->camera_x, MAX_X);
    int shift = clamp(v->y - v->camera_y - 64, HEIGHT - VIEW_H);
    int y = clamp(v->camera_y + shift, map_height*96 - VIEW_H);
    shift = y - v->camera_y;
    race_scroll((int)id, x, y);

    int wrap = origin + 256 - (y & 255), sy = (int)id * 256 + (y & 255) - origin;
    int hills = (player.bg0_y + shift - origin + 480) % 240;
    unsigned zone = race_level / 4;
    int far_x = zone == 6 && !v->zone7_bg ? x >> 4 : zone == 6 ? x >> 3 : zone && !v->bg3_x ? x >> 4 : v->bg3_x;
    int far_y = (zone ? v->bg3_y + (zone == 6 && v->zone7_bg ? 128 : 0) : y >> 8) + shift - origin;
    if (id) band = race_band(band, VIEW_H, x, sy, player.bg0_x, hills, far_x, far_y);
    else {
        f->scroll[0][0] = player.bg0_x & 255;
        f->scroll[0][1] = hills;
        f->scroll[1][0] = f->scroll[2][0] = x & 511;
        f->scroll[1][1] = f->scroll[2][1] = sy & 511;
        *band++ = (HBlankBand){0, far_x & 511, far_y & 511, RASTER_END};
    }
    if (wrap < origin + VIEW_H) band = race_band(band, wrap, x, sy - 256, player.bg0_x, hills, far_x, far_y);

    view_first = origin;
    view_end = origin + VIEW_H;
    object_top = origin - shift;
    unsigned first[2] = { sprite_count[0], sprite_count[1] };
    // Plates and cursors come before the runners, which stay behind them.
    race_hud(id, v);
    shared_sprite(1, 4, id ? 128 : 16, 0, 1);
    if (v->rank >= 0) race_plate(origin, v->rank == 4 ? PLATE_DRAW : v->rank ? PLATE_DEFEAT : PLATE_WINNER, 32);
    if (race_paused) race_plate(origin, PLATE_PAUSED, 32);
    if (race_over) race_plate(origin, PLATE_REMATCH, 54);
    if (race_over || race_paused) race_plate(origin, PLATE_MENU, 74);
    plate_first = plate_end = 0;
    if (v->rank >= 0 || race_over || race_paused) plate_first = origin + 32, plate_end = origin + 90;
    race_cursors(id, v, x, y, origin);
    race_veil(id, v->veil);

    race_runners(id, v, x, y, origin);
    rings_due = 1;
    draw_object_list(&player);
    clip_sat(VDC0, first[0], 0, 0, x, y - origin);
    clip_sat(VDC1, first[1], VDC_MAX_PATTERNS - 32 + (fields & 1)*16 + id*8, 8, x, y - origin);
    view_first = object_top = plate_first = plate_end = 0;
    view_end = HEIGHT;
    row_mask = 63;
    row_base = 0;
    loaded_rows = ROWS;
    return band;
}

static void race_frame(void)
{
    unsigned keys = race_pad(0) | race_pad(1), tap = keys & ~race_last_keys;
    race_last_keys = keys;
#ifdef PCFX_TEST_RACE
    if (fields < 600) tap = 0; // The emulator holds RUN while it boots.
#endif
#ifdef PCFX_TEST_TOUR
    // Another act and other runners every ten seconds
    static unsigned tour_field;
    if (!tour_field) tour_field = fields;
    if (fields - tour_field >= 600) {
        tour_field = fields;
        race_level = race_level % 4 ? (race_level / 4 + 1) % 7 * 4 : race_level + 1;
        PcfxChoices[0] = race_level / 4 % 5;
        PcfxChoices[1] = (PcfxChoices[0] + 2 + race_level % 4) % 5;
        race_begin();
        return;
    }
#endif
    if (race_frozen) {
        race_fade_step(colors, 0, 1);
        m4aSoundMain();
        if (tap & KEY_SELECT) {
            race_fade_out(colors, 1);
            title_request = 3;
        } else if (tap & KEY_START) {
            if (race_over) {
                race_fade_out(colors, 1);
                race_begin();
            }
            else race_paused = race_frozen = 0;
        }
        return;
    }
    // One more tick shows the plates before the match stands still.
    if (PcfxMatchOver == 3) race_over = 1;
    else if (tap & KEY_START) race_paused = 1;
    race_frozen = race_over || race_paused;

    static unsigned last_field;
    if (raster_fields - last_field > 1) race_busy = 30;
    else if (race_busy) race_busy--;
    last_field = raster_fields;

    pose_clock++;
    RasterFrame *f = 0;
    HBlankBand *bands = 0, *band = 0;
    for (unsigned id = 0; id < 2; id++) {
        PcfxLinkExec(id);
#ifdef PCFX_TEST_ITEMS
        // Player 1 uses each versus item: attack, confusion, brake, warp.
        if (!id && fields % 300 == 0 && fields >= 300 && fields <= 1200) {
            extern unsigned char *CreateRoomEvent(void);
            static const unsigned char effects[] = { 3, 0, 2, 1 };
            unsigned char *event = CreateRoomEvent();
            event[0] = 6; // ROOMEVENT_TYPE_ITEMEFFECT_APPLIED
            event[1] = effects[fields / 300 - 1];
            event[2] = 1;
        }
#endif
#ifdef PCFX_TEST_EFFECTS
        // Both runners leave a trail, and player 2 earns a lap bonus.
        extern int gPlayer[];
        extern void m4aSongNumStart(u16);
        gPlayer[8] |= 0x02000000; // MOVESTATE_BOOST_EFFECT_ON
        if (id && fields == 900) m4aSongNumStart(MUS_FANFARE);
#endif
#ifdef PCFX_TEST_WARP
        if (fields == 300 && !id) {
            // Put player 1 just before the goal: x, y in world pixels.
            extern int gPlayer[], gCamera[];
            static const int to[2] = { PCFX_TEST_WARP };
            gPlayer[2] = to[0] << 8;
            gPlayer[3] = to[1] << 8;
            gCamera[0] = to[0] - WIDTH/2;
            gCamera[1] = to[1] - HEIGHT/2;
        }
#endif
        PcfxLinkPresent(id, &race_views[id]);
        PcfxReadStage(&player);
        if (!id) {
            const u16 *frame = terrain_update((unsigned)player.ticks);
            if (frame) upload(0x2000 + animation[0]*16, frame, animation[1]);
            stage_background(200);
            raster_wait_shown();
            f = &raster_frames[raster_shown ^ 1];
            bands = band = fx_tables[raster_shown ^ 1];
            sprite_begin();
            hud_clear();
            arena_end = RACE_ART_BASE;
            arena_begin(RACE_ARENA, fields & 1);
            vram_cache_begin_frame();
        }
        band = race_view(id, band, f);
    }
    race_standing();
    if (!race_cheer && race_views[0].rank >= 0 && race_views[1].rank >= 0) {
        race_cheer = 1;
        PcfxLinkCheer();
    }
    f->bands = bands;
    f->count = (unsigned)(band - bands);
    f->split = 1;
    raster_start();
    raster_avoid_blank();
    hud_commit();
    sprite_commit_sat(VDC0);
    sprite_commit_sat(VDC1);
    arena_end = VDC_MAX_PATTERNS;
    raster_pending = 1;
    if (race_dark) race_dark--;
    wait_pcfx_field();
    fade_commit();
}
