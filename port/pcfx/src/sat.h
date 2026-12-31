#pragma once

// Keep the previous SATs intact while the engine runs tasks and loads backgrounds.
static LOW_RAM u16 sprite_sat[2][64][4];
static unsigned sprite_count[2];
// Entries past this one can still move in front of the player on VDC0.
static unsigned sprite_front;
// The lines that a view may use, and those its plates cover. clip_sat() cuts
// the pieces that cross the seam of a split screen.
static int view_first, view_end = HEIGHT, plate_first, plate_end;
static LOW_RAM u8 sprite_lines[2][HEIGHT] __attribute__((aligned(4)));

// Emulator checks can count what a field failed to show, by cause.
enum { DROP_SAT, DROP_PATTERN, DROP_PALETTE, DROP_CLIP, DROP_PLAYER, DROP_SHARED, DROP_CAUSES };
#ifdef PCFX_TEST_STATS
volatile unsigned sprite_drops[DROP_CAUSES], sprite_peak[2];
#define DROP(cause) (sprite_drops[cause]++)
#else
#define DROP(cause) ((void)0)
#endif

static inline unsigned sat_width_cells(unsigned attr)
{
    return (attr & 0x100u) ? 2u : 1u;
}

static inline unsigned sat_height_cells(unsigned attr)
{
    unsigned cgy = attr & 0x3000u;
    if (cgy == 0x3000u) return 4u;
    if (cgy == 0x1000u) return 2u;
    return 1u;
}

// Only stages turn on a background, for the HUD on VDC1.
static u16 vdc_layers[2] = { VDC_CR_SB, VDC_CR_SB };

static unsigned sat_shown[2] = { 64, 64 }; // Entries in VRAM

static void sprite_commit_sat(int chip)
{
    vdc_set_vram_write(chip, 0xff00);
    vdc_vram_stream(chip);
    const u16 *entry = sprite_sat[chip][0], *end = entry + sprite_count[chip] * 4;
    // Entries past the last table are empty already.
    unsigned count = sprite_count[chip];
    unsigned unused = count < sat_shown[chip] ? (sat_shown[chip] - count) * 4 : 0;
    sat_shown[chip] = count;
    while (entry < end) vdc_vram_put(chip, *entry++);
    while (unused--) vdc_vram_put(chip, 0);
    vdc_set_satb_address(chip, 0xff00);
    vdc_setreg(chip, VDC_REG_CR, vdc_layers[chip]);
    vdc_setreg(chip, VDC_REG_DCR, VDC_DCR_SATB_AUTO);
}

// VDC0 is behind VDC1 whatever the order of the entries. These are the pieces
// that moved there: what comes later in the list and overlaps one of them has
// to follow it, or it would show in front.
static struct { short left, top, right, bottom; } spilled[64];
static unsigned spilled_count;

static void sprite_begin(void)
{
    memset(sprite_lines, 0, sizeof sprite_lines);
    sprite_count[0] = sprite_count[1] = 0;
    sprite_front = 0;
    spilled_count = 0;
}

// Take width cells on every line, or none if one of them is full. Four lines
// share a word: adding 111 to a count above 16 sets the top bit of its byte.
static int lines_reserve(unsigned chip, unsigned first, unsigned end, unsigned width)
{
    typedef unsigned __attribute__((may_alias)) Lines;
    Lines *start = (Lines *)(sprite_lines[chip] + (first & ~3u)), *p = start;
    Lines *last = (Lines *)(sprite_lines[chip] + ((end - 1) & ~3u));
    unsigned all = width * 0x01010101u;
    unsigned head = all << ((first & 3) * 8), tail = all >> ((3 - ((end - 1) & 3)) * 8);
    unsigned step = head;
    for (;; p++) {
        if (p == last) step &= tail;
        unsigned lines = *p + step;
        if ((lines + 111u * 0x01010101u) & 0x80808080u) break;
        *p = lines;
        if (p == last) return 1;
        step = all;
    }
    // Give back what the lines above took.
    for (step = head; start < p; start++, step = all) *start -= step;
    return 0;
}

// Supports all 6 valid HuC6270 sprite shapes: 16x16, 32x16, 16x32, 32x32, 16x64, 32x64.
// A 32-wide sprite consumes two 16-pixel fetches on each covered scanline.
static int sprite_queue(int chip, int x, int y, unsigned pattern, unsigned attr)
{
    int width = (int)sat_width_cells(attr);
    int height = (int)sat_height_cells(attr) * 16;
    if (x <= -16 * width || x >= WIDTH || y <= -height || y >= HEIGHT) return 0;
    if (sprite_count[chip] >= 64) return 0;
    int first = y < 0 ? 0 : y;
    int end = y + height > HEIGHT ? HEIGHT : y + height;
    if (!lines_reserve((unsigned)chip, (unsigned)first, (unsigned)end, (unsigned)width)) return 0;
    u16 *out = sprite_sat[chip][sprite_count[chip]++];
    out[0] = y + 64;
    out[1] = x + 32;
    out[2] = pattern * 2;
    out[3] = attr;
    return 1;
}

// Take back the newest entry and its cells.
static void sprite_unqueue(int chip)
{
    const u16 *entry = sprite_sat[chip][--sprite_count[chip]];
    int y = (int)entry[0] - 64, end = y + (int)sat_height_cells(entry[3]) * 16;
    unsigned width = sat_width_cells(entry[3]);
    for (int i = y < 0 ? 0 : y; i < end && i < HEIGHT; i++) sprite_lines[chip][i] -= (u8)width;
}

// Move the newest VDC0 entry ahead of the player, behind the HUD.
static void sprite_raise(void)
{
    unsigned last = sprite_count[VDC0] - 1;
    u16 entry[4];
    memcpy(entry, sprite_sat[VDC0][last], sizeof entry);
    // The V810 libc memmove only copies upward, which smears this overlap.
    for (unsigned i = last; i > sprite_front; i--)
        memcpy(sprite_sat[VDC0][i], sprite_sat[VDC0][i - 1], sizeof entry);
    memcpy(sprite_sat[VDC0][sprite_front++], entry, sizeof entry);
}

// Spare VDC0 patterns above the live player and companion slots: afterimages,
// objects that did not fit on VDC1 and clipped copies. Two banks alternate so
// the preceding SAT can still finish scanning. Each bank remembers what its
// slots hold, since most copies are the same from one tick to the next.
enum { ARENA_MAX = 96, ARENA_NONE = 0xffff, ARENA_PLAYER = 0x8000 };
enum { SLOT_IDLE, SLOT_USED, SLOT_RECENT };
static LOW_RAM u16 arena_tags[2][ARENA_MAX];
static LOW_RAM u8 arena_slots[2][ARENA_MAX];
static u8 arena_where[2][1024]; // Where a tag was last put. Tags may share an entry.
static unsigned arena_start = ~0u, arena_end = VDC_MAX_PATTERNS, arena_bank, arena_base, arena_room;

// Something else wrote to VDC0, or the source patterns changed.
static void arena_forget(void) { arena_start = ~0u; }

static void arena_begin(unsigned start, unsigned bank)
{
    if (start != arena_start) {
        memset(arena_tags, 255, sizeof arena_tags);
        memset(arena_slots, SLOT_IDLE, sizeof arena_slots);
        arena_start = start;
        arena_room = start < arena_end ? (arena_end - start) / 2 : 0;
        if (arena_room > ARENA_MAX) arena_room = ARENA_MAX;
    }
    arena_bank = bank;
    arena_base = start + bank * arena_room;
    u8 *slots = arena_slots[bank];
    for (unsigned i = 0; i < arena_room; i++) slots[i] = slots[i] == SLOT_USED ? SLOT_RECENT : SLOT_IDLE;
}

// Find count aligned patterns that already hold tag, or else some to fill.
// Returns a VDC0 pattern number, or -1.
static int arena_take(unsigned tag, unsigned count, int *held)
{
    u16 *tags = arena_tags[arena_bank];
    u8 *slots = arena_slots[arena_bank];
    unsigned first = -arena_base & (count - 1u);
    *held = 0;
    u8 *where = arena_where[arena_bank] + (tag & 1023);
    if (tag != ARENA_NONE) {
        unsigned i = *where, j = 0;
        if (i + count <= arena_room && !((arena_base + i) & (count - 1u)))
            while (j < count && tags[i + j] == tag + j) j++;
        // The VDC1 cache slots change what they hold. Trust those copies
        // for this field only.
        if (j == count && (slots[i] == SLOT_USED || tag >= ARENA_PLAYER || tag < VDC1_OBJECT_BASE + VDC1_FIXED_OBJECTS)) {
            for (j = 0; j < count; j++) slots[i + j] = SLOT_USED;
            *held = 1;
            return (int)(arena_base + i);
        }
    }
    // Keep what the last use of this bank needed as long as there is room.
    // Single patterns fill from the end so that large blocks stay free.
    for (int recent = 0; recent < 2; recent++) {
        for (unsigned n = first; n + count <= arena_room; n += count) {
            unsigned i = count > 1 ? n : arena_room - 1 - n, j = 0;
            while (j < count && (slots[i + j] == SLOT_IDLE || (recent && slots[i + j] == SLOT_RECENT))) j++;
            if (j < count) continue;
            for (j = 0; j < count; j++) {
                slots[i + j] = SLOT_USED;
                tags[i + j] = (u16)(tag == ARENA_NONE ? tag : tag + j);
            }
            if (tag != ARENA_NONE) *where = (u8)i;
            return (int)(arena_base + i);
        }
    }
    return -1;
}

// Copy native patterns only when VDC1 runs out of entries or line fetches.
// Repeated pieces (e.g. boss chain links, projectiles, explosions) share one.
static int spill_object(int x, int y, unsigned pattern, unsigned attr)
{
    unsigned count = sat_width_cells(attr) * sat_height_cells(attr);
    if (!sprite_queue(VDC0, x, y, 0, attr)) return DROP_SAT;
    int held, slot = arena_take(pattern, count, &held);
    if (slot < 0) {
        sprite_unqueue(VDC0);
        return DROP_PATTERN;
    }
    sprite_sat[VDC0][sprite_count[VDC0] - 1][2] = (u16)(slot * 2);
    if (held) return -1;
    vdc_set_vram_read(VDC1, pattern * 64);
    vdc_vram_stream(VDC1);
    vdc_set_vram_write(VDC0, (unsigned)slot * 64);
    vdc_vram_stream(VDC0);
    for (unsigned i = 0; i < count * 64; i++) vdc_vram_put(VDC0, vdc_vram_get(VDC1));
    return -1;
}

static int under_spilled(int x, int y, int w, int h)
{
    for (unsigned i = 0; i < spilled_count; i++)
        if (x < spilled[i].right && x + w > spilled[i].left && y < spilled[i].bottom && y + h > spilled[i].top)
            return 1;
    return 0;
}

// Show a piece on whichever chip has room for it. When neither can take it
// whole, halve it, since only some of its lines or patterns may be short.
// raise puts what lands on VDC0 in front of the player.
static void place_object(int x, int y, unsigned pattern, unsigned attr, int raise)
{
    int w = (int)sat_width_cells(attr) * 16, h = (int)sat_height_cells(attr) * 16;
    if (x <= -w || x >= WIDTH || y <= view_first - h || y >= view_end) return;
    int failed = DROP_SAT;
    if (h > 16 && ((view_first && y < view_first) || (view_end < HEIGHT && y + h > view_end)))
        goto halve;
    // VDC1 is in front of the plates.
    int plate = y < plate_end && y + h > plate_first && x < 176 && x + w > 80;
    int covered = !plate && under_spilled(x, y, w, h);
    if (!plate && !covered && sprite_queue(VDC1, x, y, pattern, attr)) return;
    failed = spill_object(x, y, pattern, attr);
    if (failed < 0) {
        if (raise) sprite_raise();
        if (spilled_count < sizeof spilled / sizeof *spilled) {
            spilled[spilled_count].left = (short)x;
            spilled[spilled_count].top = (short)y;
            spilled[spilled_count].right = (short)(x + w);
            spilled[spilled_count++].bottom = (short)(y + h);
        }
        return;
    }
    if (w == 16 || (sprite_count[VDC0] >= 64 && sprite_count[VDC1] >= 64)) {
        // Out of order beats missing.
        if (covered && sprite_queue(VDC1, x, y, pattern, attr)) return;
        DROP(failed);
        return;
    }
halve:;
    unsigned half = (unsigned)(w * h) >> 9;
    if (h == 16) {
        unsigned swap = attr & 0x0800 ? half : 0;
        attr &= ~0x0100u;
        place_object(x, y, pattern + swap, attr, raise);
        place_object(x + 16, y, pattern + (swap ^ half), attr, raise);
        return;
    }
    unsigned swap = attr & 0x8000 ? half : 0;
    attr = (attr & ~0x3000u) | (h == 64 ? 0x1000u : 0);
    place_object(x, y, pattern + swap, attr, raise);
    place_object(x, y + h / 2, pattern + (swap ^ half), attr, raise);
}
