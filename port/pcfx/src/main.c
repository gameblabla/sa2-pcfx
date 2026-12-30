#include <pcfx/types.h>
#include <pcfx/king.h>
#include <pcfx/tetsu.h>
#include "input.h"
#include "wait_frame.h"
#include "world.h"
#include "actors.h"
#include "screens.h"
#include "tilemaps.h"

static u8 screen_bank[48*1024] __attribute__((aligned(4)));
static const u16 *cloud_map, *cloud_tiles;
static unsigned cloud_bytes;
static Player player;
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

static void upload(unsigned addr, const u16 *data, unsigned bytes)
{
    king_set_kram_write(addr, 1);
    for (unsigned i = 0; i < bytes/2; i++)
        king_kram_write(data[i]);
}

static void display(void)
{
    static u16 code[] = {
        KING_CODE_BG1_BATCG_0, KING_CODE_BG1_BATCG_1,
        KING_CODE_BG2_BATCG_0, KING_CODE_BG2_BATCG_1,
        KING_CODE_NOP, KING_CODE_NOP, KING_CODE_BG1_BAT_0, KING_CODE_BG2_BAT_0,
        KING_CODE_BG0_BATCG_0, KING_CODE_BG0_BATCG_1,
        KING_CODE_BG3_BATCG_0, KING_CODE_BG3_BATCG_1,
        KING_CODE_NOP, KING_CODE_NOP, KING_CODE_BG0_BAT_0, KING_CODE_BG3_BAT_0
    };
    const king_bg layers[] = {KING_BG0, KING_BG1, KING_BG2, KING_BG3};
    const unsigned bat[] = {0x20000, 0, 4096, 0x21000};
    const unsigned cg[] = {0x22000, 0x2000, 0x2000, 0x2a000};
    king_init();
    king_set_kram_mode(1);
    king_set_kram_pages(1,0,0,1);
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
    for (int i=0; i<256; i++) tetsu_set_palette(i, colors[i]);
    upload(cg[1], terrain_lookup + 4096, terrain_bytes);
    upload(cg[3], scenery, scenery_bytes);
    upload(cg[0], cloud_tiles, cloud_bytes);
    for (int i=0; i<4096; i++) {
        put(bat[0]+i, cloud_map[(i/64%30)*32+(i&31)]);
        put(bat[3]+i, sky[i]);
    }
    for (int i=0; i<4; i++) {
        king_set_bg_size(layers[i],KING_BGSIZE_512,KING_BGSIZE_512,0,0);
        king_set_bat_cg_addr(layers[i],bat[i]>>10,cg[i]>>10);
        king_set_scroll(layers[i],0,0);
    }
    int mode = KING_BGMODE_BAT | KING_BGMODE_16_PAL;
    king_set_bg_mode(mode,mode,mode,mode);
    king_set_bg_prio(2,4,3,1,0);
    king_write_microprogram(code,0,16);
    king_enable_microprogram();
    tetsu_set_video_mode(TETSU_LINES_262,0,TETSU_DOTCLOCK_5MHz,
                         TETSU_COLORS_256,TETSU_COLORS_16,0,1,1,1,1,1,0);
}

#include <eris/cd.h>
#include "lbas.h"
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

int load_act(unsigned index)
{
    if (index >= sizeof acts / sizeof acts[0]) return 0;
    unsigned bytes = acts[index].bytes;
    if (eris_cd_read(BINARY_LBA_LEVEL_BIN + acts[index].sector, level_start, bytes) != bytes
        || bytes < 40 || !read_entities(level_start, bytes)) return 0;
    unsigned collision = read32(level_start) - ACT_BASE;
    if (collision > bytes-36) return 0;
    unsigned dimensions = read32(level_start+collision+24);
    map_width = dimensions & 65535;
    map_height = dimensions >> 16;
    if (map_width < 3 || map_height < 3) return 0;
    unsigned offset = read32(level_start+32) - ACT_BASE;
    terrain_bytes = read32(level_start+36);
    if (offset > bytes || (offset & 2047) || !terrain_bytes || terrain_bytes > 4096*32
        || (terrain_bytes & 31) || bytes-offset < 8192+terrain_bytes) return 0;
    unsigned scene = offset + 8192 + terrain_bytes;
    if (bytes-scene < 4+512+8192) return 0;
    scenery_bytes = read32(level_start+scene);
    if (!scenery_bytes || scenery_bytes > 2048*32 || (scenery_bytes & 31)
        || scenery_bytes > bytes-scene-4-512-8192) return 0;
    colors = (const u16 *)(level_start+scene+4);
    sky = colors+256;
    scenery = sky+4096;
    terrain_lookup = (const unsigned short *)(level_start+offset);
    bind_act(index);
    return 1;
}

static int load_bank(unsigned lba, u8 *start, u8 *end)
{
    unsigned bytes = (unsigned)end - (unsigned)start;
    return eris_cd_read(lba, start, bytes) == bytes;
}

static int load_screen(unsigned id)
{
    if (id >= sizeof screens / sizeof screens[0]) return 0;
    unsigned bytes = screens[id].bytes;
    if (bytes < 544 || bytes > sizeof screen_bank || (bytes & 2047)) return 0;
    if (!load_bank(BINARY_LBA_SCREENS_BIN + screens[id].sector,
                   screen_bank, screen_bank+bytes)) return 0;
    unsigned w = read32(screen_bank), h = read32(screen_bank+4);
    unsigned depth = read32(screen_bank+8), size = read32(screen_bank+12);
    return w && h && w <= 128 && h <= 128 && (depth == 4 || depth == 8)
        && size && size <= bytes-544 && w*h*2 <= bytes-544-size;
}

static int load_clouds(void)
{
    if (!load_screen(TM_STAGE_1_BG_0_COPY) || read32(screen_bank) != 32
        || read32(screen_bank+4) != 30 || read32(screen_bank+8) != 4) return 0;
    cloud_bytes = read32(screen_bank+12);
    cloud_map = (const u16 *)(screen_bank+544);
    cloud_tiles = cloud_map+32*30;
    return 1;
}

extern void EngineInit(void);
extern void VBlankIntrWait(void);
extern void sample_game_input(unsigned *, unsigned *, unsigned *);
extern int take_reset_request(void);

void wait_pcfx_field(void) { game_screen_wait_frame(); }
unsigned pcfx_keys(void) { return translate_pad(contrlr_pad_read(0)); }

int main(void)
{
    Controls state = {0};
    EngineInit();
    if (!load_act(0) || !load_clouds()
        || !load_bank(BINARY_LBA_GRAPHICS_BIN, graphics_start, graphics_end)) {
        errors = 0x100;
        return 1;
    }
    display();
    restart(&player);
    state.x = clamp(player.x/Q-104,MAX_X);
    state.y = clamp(player.feet/Q-137,MAX_Y);
    int camera = 0;
    contrlr_pad_init(0);
    for (;;) {
        sample_game_input(&state.held, &state.pressed, &state.released);
        if (state.pressed & KEY_START) state.paused ^= 1;
        if (state.pressed & KEY_SELECT) camera ^= 1;
        if (camera) pan(&state, MAX_X, MAX_Y);
        else simulate(&player, &state);
        held = state.held;
        pressed = state.pressed;
        if ((state.pressed || state.released) && pad_count < 32) {
            pad_trace[pad_count].tick = fields;
            pad_trace[pad_count].state = state;
            pad_count++;
        }
        int x = state.x, y = state.y;
        update(x,y);
        VBlankIntrWait();
        if (take_reset_request()) {
            EngineInit();
            restart(&player);
            state.paused = camera = 0;
            continue;
        }
        draw(&player, &state, camera);
        king_set_scroll(KING_BG1,x&511,y&511);
        king_set_scroll(KING_BG2,x&511,y&511);
        king_set_scroll(KING_BG0,x>>6,y>>9);
        king_set_scroll(KING_BG3,(x>>4)&511,0);
        fields++;
    }
}
