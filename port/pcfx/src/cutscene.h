#pragma once

/*
 * Character unlock slide cutscenes (Cream, Tails, Knuckles) driven directly
 * from SA2's level_endings.c tasks using the offline-baked tilemaps already
 * stored in build/screens.bin (TM_STORYFRAME_* and dialogue banners).
 *
 * A new slide pushes the old one out to the left while the dialogue drops off
 * the bottom and comes back. The two slides of a change are on KING BG3 and
 * BG2 with a palette each, so all of it is scrolling.
 */

static int cutscene_bg_ids[3] = { -1, -1, -1 };

// KING planes for GBA BG0 (unlock caption), BG1 (dialogue) and BG2 (slide).
// The 240x160 picture sits one tile in and five tiles down. BG0 does not wrap
// at 512 like the others, it shows its sub-screen there. Keep its scroll positive.
// The last entry is the slide's second plane, in maps and tiles that only
// stages use.
static const struct { u16 bat, cg, row; } cutscene_planes[4] = {
    { 0x20000 >> 10, 0x22000 >> 10, 10 },   // GBA scroll -36, moved up four lines
    { 0x00000 >> 10, 0x02000 >> 10, 20 },   // GBA scroll -120
    { 0x21000 >> 10, 0x2a000 >> 10, 5 },
    { KRAM_BG2_BAT_ADDR >> 10, 0x06000 >> 10, 5 },
};

// Ticks of each part of a change, and how far the two captions travel.
enum { CUTSCENE_TEXT_TICKS = 12, CUTSCENE_SLIDE_TICKS = 24, CUTSCENE_CAPTION_TICKS = 20 };
enum { CUTSCENE_TEXT_DROP = 88, CUTSCENE_CAPTION_DROP = 120 };
enum { CUTSCENE_IDLE, CUTSCENE_TEXT_OUT, CUTSCENE_LOAD, CUTSCENE_SLIDE, CUTSCENE_TEXT_IN };

static struct {
    u8 state, tick;
    u8 front;        // Plane of the slide on screen: 0 is BG3, 1 is BG2.
    u8 slides;       // Slides shown so far
    u8 caption;      // The unlock caption is up, or on its way.
    u8 caption_tick;
    u8 dirty;        // The colors changed.
} cutscene;

// The colors stay in the loaded slides: BG3's and the captions' in the first
// 256, BG2's in the second.
static const u16 *cutscene_colors[2], *cutscene_caption_colors;
static unsigned cutscene_fade_key;

// What the next vertical blank shows.
static struct { u16 slide[2], text, caption; u8 planes; } cutscene_next;

// Four consecutive slides and five localized captions share the act arena.
static unsigned cutscene_first[2];

static COLD const u8 *cutscene_bank(unsigned bg)
{
    unsigned group = bg != 2;
    unsigned id = cutscene_bg_ids[bg];
    return level_start + group * 0x10000 + (screens[id].sector - screens[cutscene_first[group]].sector) * 2048;
}

static COLD int cutscene_preload(unsigned group, unsigned first, unsigned count)
{
    if (first > sizeof screens / sizeof screens[0] - count) return 0;
    unsigned sector = screens[first].sector, bytes = 0;
    for (unsigned i = first; i < first + count; i++) {
        if (screens[i].sector != sector + bytes / 2048 || screens[i].bytes < 544 || screens[i].bytes > 0x4000)
            return 0;
        bytes += screens[i].bytes;
    }
    u8 *bank = level_start + group * 0x10000;
    cutscene_first[group] = first;
    return bytes <= 0x10000 && load_bank(BINARY_LBA_SCREENS_BIN + sector, bank, bank + bytes);
}

static COLD int cutscene_select_bg(unsigned bg, unsigned id)
{
    unsigned first = cutscene_first[bg != 2];
    if (id - first >= (bg == 2 ? 4u : 5u)) return 0;
    cutscene_bg_ids[bg] = id;
    unsigned bytes = screens[id].bytes;
    const u8 *bank = cutscene_bank(bg);
    unsigned w = read32(bank), h = read32(bank + 4), size = read32(bank + 12);
    return w == 30 && h && h <= 20 && w * h * 2 <= bytes - 544 && size <= bytes - 544 - w * h * 2;
}

// Draw the picture of GBA background bg into the KING plane given.
static COLD void cutscene_upload(unsigned bg, unsigned plane)
{
    const u8 *bank = cutscene_bank(bg);
    unsigned w = read32(bank), size = read32(bank + 12);
    int h = read32(bank + 4), top = cutscene_planes[plane].row;
    const u16 *palette = (const u16 *)(bank + 32), *map = palette + 256, *cg = map + w * h;
    unsigned cg_addr = cutscene_planes[plane].cg << 10;
    // Pattern 0 is ordinary art. Captions need a blank one around them.
    static const u16 blank[16];
    unsigned empty = size / 32;
    upload(cg_addr, cg, size);
    upload(cg_addr + size / 2, blank, sizeof blank);
    if (bg == 2) {
        // A slide leaves banks 14 and 15 to the captions, whose colors it also carries.
        cutscene_colors[plane == 3] = palette;
        cutscene_caption_colors = palette;
        cutscene.dirty = 1;
    }
    king_set_kram_write(cutscene_planes[plane].bat << 10, 1);
    king_kram_stream();
    for (int y = 0; y < 64; y++) {
        for (int x = 0; x < 64; x++) {
            int sx = x - 1, sy = y - top;
            if (bg == 2 && x < 32) {
                // Extend the border color of the slide to the PC-FX picture.
                // The other half of the plane stays empty for the slide to move into.
                sx = sx < 0 ? 0 : sx >= (int)w ? (int)w - 1 : sx;
                sy = sy < 0 ? 0 : sy >= h ? h - 1 : sy;
            }
            int inside = sx >= 0 && sx < (int)w && sy >= 0 && sy < h;
            king_kram_put(inside ? map[sy * w + sx] : empty);
        }
    }
}

// 0 to range over the ticks, easing at both ends.
static COLD unsigned cutscene_ease(unsigned tick, unsigned ticks, unsigned range)
{
    return range * tick * tick * (3 * ticks - 2 * tick) / (ticks * ticks * ticks);
}

static COLD void cutscene_load(void)
{
    cutscene_upload(1, 1);
    cutscene_upload(2, (cutscene.front ^ (cutscene.slides != 0)) ? 3 : 2);
}

// Move on by one tick, ahead of the vertical blank that shows it.
static COLD void cutscene_step(void)
{
    unsigned text = 0, pan = 0;
    int sliding = 0;
    switch (cutscene.state) {
    case CUTSCENE_TEXT_OUT:
        text = cutscene_ease(++cutscene.tick, CUTSCENE_TEXT_TICKS, CUTSCENE_TEXT_DROP);
        if (cutscene.tick >= CUTSCENE_TEXT_TICKS) cutscene.state = CUTSCENE_LOAD;
        break;
    case CUTSCENE_LOAD:
        // The dialogue is off screen and the back plane is off: redraw both.
        cutscene_load();
        cutscene.state = CUTSCENE_SLIDE;
        cutscene.tick = 0;
        text = CUTSCENE_TEXT_DROP;
        pan = 0;
        sliding = 1;
        break;
    case CUTSCENE_SLIDE:
        text = CUTSCENE_TEXT_DROP;
        pan = cutscene_ease(++cutscene.tick, CUTSCENE_SLIDE_TICKS, 256);
        sliding = 1;
        if (cutscene.tick >= CUTSCENE_SLIDE_TICKS) {
            if (cutscene.slides++) cutscene.front ^= 1;
            cutscene.state = CUTSCENE_TEXT_IN;
            cutscene.tick = 0;
            sliding = 0;
        }
        break;
    case CUTSCENE_TEXT_IN:
        text = CUTSCENE_TEXT_DROP - cutscene_ease(++cutscene.tick, CUTSCENE_TEXT_TICKS, CUTSCENE_TEXT_DROP);
        if (cutscene.tick >= CUTSCENE_TEXT_TICKS) cutscene.state = CUTSCENE_IDLE;
        break;
    }

    // The first slide has nothing to push out.
    unsigned back = cutscene.front ^ (cutscene.slides != 0);
    cutscene_next.planes = cutscene.slides ? 1u << cutscene.front : 0;
    cutscene_next.slide[cutscene.front] = 0;
    if (sliding) {
        cutscene_next.slide[cutscene.front] = (u16)pan;
        cutscene_next.slide[back] = (u16)((256 + pan) & 511);
        cutscene_next.planes |= 1u << back;
    }
    cutscene_next.text = (u16)((512 - text) & 511);
    if (cutscene.caption) {
        if (cutscene.caption_tick < CUTSCENE_CAPTION_TICKS) cutscene.caption_tick++;
        cutscene_next.caption = (u16)(4 + CUTSCENE_CAPTION_DROP
            - cutscene_ease(cutscene.caption_tick, CUTSCENE_CAPTION_TICKS, CUTSCENE_CAPTION_DROP));
    }
}

static COLD void cutscene_fade(void)
{
    unsigned control, alpha, brightness;
    cutscene_step();
    PcfxReadBlend(&control, &alpha, &brightness);
    unsigned effect = (control >> 6) & 3u, y = brightness & 31u;
    if (effect < 2u) y = 0;
    else if (y > 16u) y = 16u;
    unsigned key = y ? effect << 8 | y : 0;
    if (key == cutscene_fade_key && !cutscene.dirty) return;
    cutscene_fade_key = key;
    cutscene.dirty = 0;
    for (unsigned i = 0; i < 512; i++) {
        const u16 *from = (i & 255) >= 224 ? (i < 256 ? cutscene_caption_colors : 0) : cutscene_colors[i >> 8];
        u16 c = from ? from[i & 255] : 0x0088;
        fade_pal[i] = y ? blend_yuv(c, effect == 2u ? 0xfd88u : 0x0288u, y) : c;
    }
    fade_ready = 512;
}

static COLD void cutscene_commit(void)
{
    const int mode = KING_BGMODE_BAT | KING_BGMODE_16_PAL;
    king_set_scroll(KING_BG3, cutscene_next.slide[0], 0);
    king_set_scroll(KING_BG2, cutscene_next.slide[1], 0);
    king_set_scroll(KING_BG1, 0, cutscene_next.text);
    king_set_scroll(KING_BG0, 0, cutscene_next.caption);
    // The dialogue waits for the first slide with the rest. It is also off while
    // its tiles are replaced, or its empty cells would show some of them.
    int text = cutscene_next.planes && cutscene.state != CUTSCENE_LOAD;
    king_set_bg_mode(cutscene.caption ? mode : 0, text ? mode : 0,
                     cutscene_next.planes & 2 ? mode : 0, cutscene_next.planes & 1 ? mode : 0);
}

COLD void PcfxCutsceneEnter(unsigned slide, unsigned dialogue)
{
    begin_screen_load();
    resident_act = -1;
    resident_actors_sector = -1;
    cutscene_active = cutscene_preload(0, slide, 4) && cutscene_preload(1, dialogue, 5);
    if (!cutscene_active) { errors |= 0x4000; return; }
    cutscene_bg_ids[0] = cutscene_bg_ids[1] = cutscene_bg_ids[2] = -1;
    memset(&cutscene, 0, sizeof cutscene);
    memset(&cutscene_next, 0, sizeof cutscene_next);
    cutscene_colors[0] = cutscene_colors[1] = cutscene_caption_colors = 0;
    cutscene_fade_key = 0;
    cutscene.dirty = 1;

    install_stage_fetch();
    king_set_bg_prio(3, 4, 2, 1, 0);
    tetsu_set_priorities(6, 5, 3, 4, 2, 1, 7);
    tetsu_set_king_palette(0, 0, 256, 0);
    const king_bg planes[] = {KING_BG0, KING_BG1, KING_BG3, KING_BG2};
    place_bg0(KING_BGSIZE_512, cutscene_planes[0].bat << 10, cutscene_planes[0].cg << 10);
    for (unsigned i = 0; i < 4; i++) {
        if (i) {
            king_set_bg_size(planes[i], KING_BGSIZE_512, KING_BGSIZE_512, 0, 0);
            king_set_bat_cg_addr(planes[i], cutscene_planes[i].bat, cutscene_planes[i].cg);
        }
        king_set_scroll(planes[i], 0, 0);
    }
    king_set_bg_mode(0, 0, 0, 0);
    king_enable_microprogram();
    menu_pending = 0;
}

COLD void PcfxCutsceneBg(unsigned bg_id, unsigned tilemap_id)
{
    if (!cutscene_active) return;
    if (bg_id > 2 || cutscene_bg_ids[bg_id] == (int)tilemap_id) return;
    // A skipped change finishes at once: its pictures are about to be replaced.
    if (bg_id == 1 && (cutscene.state == CUTSCENE_SLIDE || cutscene.state == CUTSCENE_TEXT_IN)) {
        if (cutscene.state == CUTSCENE_SLIDE && cutscene.slides++) cutscene.front ^= 1;
        cutscene.state = CUTSCENE_IDLE;
    }
    if (!cutscene_select_bg(bg_id, tilemap_id)) { errors |= 0x4000; return; }
    if (bg_id == 0) {
        cutscene_upload(0, 0);
        cutscene.caption = 1;
        cutscene.caption_tick = 0;
        cutscene_next.caption = 4 + CUTSCENE_CAPTION_DROP;
    } else if (bg_id == 2 && cutscene.state == CUTSCENE_IDLE) {
        // The engine draws the caption before its slide, so both ids are here now.
        cutscene.state = cutscene.slides ? CUTSCENE_TEXT_OUT : CUTSCENE_LOAD;
        cutscene.tick = 0;
    }
}

COLD void PcfxCutsceneExit(void)
{
    if (cutscene_active) {
        tetsu_set_king_palette(0, 0, 0, 0);
        // The fades here went around these caches.
        screen_fade_shown = ~0u;
        title_last_fade = -1;
    }
    cutscene_active = 0;
    fade_ready = 0;
    cutscene_bg_ids[0] = cutscene_bg_ids[1] = cutscene_bg_ids[2] = -1;
}
