#pragma once
#include <pcfx/vdc.h>
#include "play.h"
#include "entities.h"

static void init_actors(void)
{
    vdc_init_5MHz(VDC0);
    vdc_init_5MHz(VDC1);
    tetsu_set_vdc_palette(0,256);
    for (unsigned i=0; i<sizeof actor_colors/2; i++) tetsu_set_palette(256+i,actor_colors[i]);
    vdc_set_vram_write(VDC0,0x2000);
    for (unsigned i=0; i<sizeof actor_tiles/2; i++)
        vdc_vram_write(VDC0,actor_tiles[i]);
    vdc_setreg(VDC0,VDC_REG_CR,VDC_CR_SB);
    vdc_setreg(VDC0,VDC_REG_DCR,VDC_DCR_SATB_AUTO);
}

static void sprite(int x, int y, int pattern, int attr)
{
    vdc_vram_write(VDC0,y+64);
    vdc_vram_write(VDC0,x+32);
    vdc_vram_write(VDC0,VDC_SPR_PATTERN((0x2000+pattern*64)));
    vdc_vram_write(VDC0,attr);
}

// The engine publishes extended OAM in display order. Each HUD entry
// references a complete preconverted frame through its logical OBJ slot.
static int draw_hud(const StageView *view)
{
    const unsigned short *entry = view->oam;
    int n = 0;
    for (unsigned i = 0; i < 128; i++, entry += 6) {
        int x = (short)entry[0], y = (short)entry[1];
        if (x >= WIDTH || y >= HEIGHT || x <= -64 || y <= -32 || (entry[2] & 3) == 2) continue;
        unsigned key = view->keys[entry[4] & 1023];
        for (unsigned j = 0; j < sizeof hud_frames / sizeof *hud_frames; j += 6) {
            const unsigned short *f = hud_frames + j;
            unsigned candidate = f[0] | ((unsigned)f[1] << 16);
            if (candidate > key) break;
            if (candidate != key) continue;
            for (int k = 0; k < f[5] && n < 48; k++) {
                sprite(x + 16*(k%f[4]), y + 16*(k/f[4]), f[2]+k, f[3]);
                n++;
            }
            break;
        }
    }
    return n;
}

static void draw(const StageView *p, const Controls *c, int camera)
{
    int n = 0;
    vdc_set_vram_write(VDC0,0xff00);
    if (!camera) {
        n = draw_hud(p);
        int frame = !p->grounded ? 9+(p->ticks/3)%4 : p->vx ? 1+(p->ticks/4)%8 : 0;
        for (int i=frame_start[frame]; i<frame_start[frame+1]; i++) {
            int dx = piece_xy[2*i]-128, dy = piece_xy[2*i+1]-128;
            if (p->left) dx = -dx-16;
            sprite(p->x-c->x+dx,p->y+17-c->y+dy,i,p->left<<11);
            n++;
        }
    }
    for (int i=0; i<ring_count && n<64; i++) {
        int x = rings[2*i]-c->x-8, y = rings[2*i+1]-c->y-8;
        if (x>=WIDTH) continue;
        if (p->rings && p->rings[ring_offset[i]] != 254 && x>-16 && y>-16 && y<HEIGHT) {
            sprite(x,y,frame_start[13+p->ticks/6%4],1);
            n++;
        }
    }
    while (n++<64) sprite(0,-64,0,0);
    vdc_set_satb_address(VDC0,0xff00);
}
