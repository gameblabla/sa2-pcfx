#pragma once
#include "../build/title.h"
#ifndef BINARY_LBA_TITLE_BIN
#define BINARY_LBA_TITLE_BIN 0
#endif

extern void CreateTitleScreenAndSkipIntro(void);
extern unsigned PcfxTitleLogo(void);
static unsigned label_count;
static int start_game;

void PcfxStartStory(void) { start_game = 1; }

void PcfxTitleSprite(unsigned anim, unsigned variant, int x, int y, unsigned selected)
{
    for (unsigned i = 0; i < sizeof labels / sizeof *labels; i++) {
        const __typeof__(*labels) *f = labels+i;
        if (f->anim != anim || f->variant != variant) continue;
        if (anim == 830) {
            x = (WIDTH-f->w)/2;
            y = HEIGHT-f->h-4;
        } else {
            x -= f->w/2;
            y -= f->h/2;
        }
        unsigned pattern = f->first;
        for (int dy=0; dy<f->h; dy+=16) {
            for (int dx=0; dx<f->w; dx+=16, pattern++) {
                if (x+dx <= -16 || x+dx >= WIDTH || label_count >= 64) continue;
                vdc_vram_put(VDC1,y+dy+64);
                vdc_vram_put(VDC1,x+dx+32);
                vdc_vram_put(VDC1,pattern*2);
                vdc_vram_put(VDC1,f->pal + (anim != 830 && variant && !selected ? 8 : 0));
                label_count++;
            }
        }
        break;
    }
}

// Both title planes share the original palette. Use the vacant act window
// for sector reads so the player dictionary and Leaf Forest clouds survive.
static int title_plane(unsigned id, int logo)
{
    unsigned bytes = screens[id].bytes;
    if (bytes < 2048 || bytes > sizeof screen_bank ||
        !load_bank(BINARY_LBA_SCREENS_BIN+screens[id].sector, level_start, level_start+bytes)) return 0;
    unsigned w = read32(level_start), h = read32(level_start+4);
    unsigned size = read32(level_start+12);
    if (w != (logo ? 26 : 32) || h != (logo ? 10 : 64) ||
        read32(level_start+8) != (logo ? 8 : 4) || size > bytes-544-w*h*2) return 0;
    const u16 *palette = (const u16 *)(level_start+32);
    const u16 *map = palette+256;
    if (!logo) for (int i=0; i<256; i++) tetsu_set_palette(i,palette[i]);
    upload(logo ? 0x2000 : 0x2a000, map+w*h, size);
    for (int y=0; y<64; y++) for (int x=0; x<64; x++) {
        unsigned tile = logo ? (x>=3 && x<29 && y>=3 && y<13 ? map[(y-3)*26+x-3] : 0)
                             : map[y*32+(x&31)];
        put((logo ? 0 : 0x21000)+y*64+x,tile);
    }
    return 1;
}

static int title_menu(Controls *state)
{
    king_disable_microprogram();
    if (!title_plane(TM_TITLE_SCREEN_BG,0) || !title_plane(PcfxTitleLogo(),1)
        || !load_bank(BINARY_LBA_TITLE_BIN,level_start,level_start+TITLE_BYTES)) return 0;
    const u16 *data = (const u16 *)level_start;
    for (int i=0; i<256; i++) tetsu_set_palette(256+i,data[i]);
    vdc_set_vram_write(VDC1,0);
    vdc_vram_stream(VDC1);
    for (unsigned i=256; i<TITLE_BYTES/2; i++) vdc_vram_put(VDC1,data[i]);
    u16 logo_fetch[] = { KING_CODE_BG1_BATCG_2, KING_CODE_BG1_BATCG_3 };
    king_write_microprogram(logo_fetch,2,2);
    king_set_bg_mode(0,KING_BGMODE_BAT|KING_BGMODE_256_PAL,0,KING_BGMODE_BAT|KING_BGMODE_16_PAL);
    king_enable_microprogram();
    in_title = 1;
    CreateTitleScreenAndSkipIntro();
    while (!start_game) {
        vdc_set_vram_write(VDC1,0xff00);
        vdc_vram_stream(VDC1);
        label_count = 0;
        run_game_frame(&state->held,&state->pressed,&state->released);
        while (label_count++ < 64) for (int i=0; i<4; i++) vdc_vram_put(VDC1,0);
        vdc_set_satb_address(VDC1,0xff00);
        vdc_setreg(VDC1,VDC_REG_CR,VDC_CR_SB);
        vdc_setreg(VDC1,VDC_REG_DCR,VDC_DCR_SATB_AUTO);
    }
    in_title = 0;
    king_disable_microprogram();
    u16 terrain_fetch[] = { KING_CODE_BG2_BATCG_0, KING_CODE_BG2_BATCG_1 };
    king_write_microprogram(terrain_fetch,2,2);
    for (unsigned i=0; i<sizeof actor_colors/2; i++) tetsu_set_palette(256+i,actor_colors[i]);
    return 1;
}
