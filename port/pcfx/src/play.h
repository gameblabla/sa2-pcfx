#pragma once
#include "world.h"
#include "input.h"

enum { RINGS = sizeof rings / sizeof rings[0] / 2, Q = 256 };
typedef struct {
    int x, feet, vx, vy, grounded, left, ticks, count, layer;
    unsigned char taken[RINGS];
} Player;

void leaf_collision_init(void);
int leaf_solid(int layer, int x, int y, int ignore_platforms);

static void restart(Player *p)
{
    leaf_collision_init();
    p->x = 96*Q;
    p->feet = 672*Q;
    p->layer = 1;
    p->grounded = 1;
    p->vx = p->vy = p->left = p->ticks = p->count = 0;
    for (int i=0; i<RINGS; i++) p->taken[i] = 0;
}

// Leaf Forest toggle_player_layer.c tests the player origin inclusively.
static int layer_at(int layer, int x, int y)
{
    for (unsigned i=0; i<sizeof triggers/sizeof triggers[0]; i+=5) {
        const unsigned short *t = triggers+i;
        if (x>=t[0] && y>=t[1] && x<=t[2] && y<=t[3]) layer = t[4];
    }
    return layer;
}


static int floor_at(int layer, int x, int y)
{
    return leaf_solid(layer,x-5,y,0) || leaf_solid(layer,x+5,y,0);
}

static void simulate(Player *p, Controls *c)
{
    if (c->paused) return;
    if (c->pressed & KEY_L) restart(p);
    int dir = !!(c->held & KEY_RIGHT) - !!(c->held & KEY_LEFT);
    if (dir) {
        p->left = dir < 0;
        p->vx += dir * (dir*p->vx < 0 ? 96 : 24);
        p->vx = clamp(p->vx+8*Q,16*Q)-8*Q;
    } else if (p->grounded) {
        p->vx += p->vx > 24 ? -24 : p->vx < -24 ? 24 : -p->vx;
    }
    if (p->grounded && (c->pressed & KEY_A)) {
        p->grounded = 0;
        p->vy = -7*Q;
    }
    if ((c->released & KEY_A) && p->vy < -3*Q) p->vy = -3*Q;

    int target = clamp(p->x+p->vx-6*Q,(MAX_X+WIDTH-12)*Q)+6*Q;
    int x = p->x/Q, y = p->feet/Q;
    int step = target > p->x ? 1 : -1;
    while (x != target/Q) {
        int edge = x+step*6;
        if (leaf_solid(p->layer,edge,y-10,1) || leaf_solid(p->layer,edge,y-23,1)) {
            target = x*Q;
            p->vx = 0;
            break;
        }
        x += step;
        if (p->grounded) {
            int surface = y;
            while (surface > y-8 && floor_at(p->layer,x,surface-1)) surface--;
            while (surface < y+8 && !floor_at(p->layer,x,surface)) surface++;
            if (surface == y+8) p->grounded = 0;
            else p->feet = (y = surface)*Q;
        }
    }
    p->x = target;
    if (!p->grounded) {
        if (p->vy < 12*Q) p->vy += 48;
        target = p->feet+p->vy;
        step = p->vy < 0 ? -1 : 1;
        while (y != target/Q) {
            y += step;
            if (step > 0 && floor_at(p->layer,x,y) && !floor_at(p->layer,x,y-5)) {
                while (floor_at(p->layer,x,y-1)) y--;
                target = y*Q;
                p->grounded = 1;
                p->vy = 0;
                break;
            }
            if (step < 0 && (leaf_solid(p->layer,x-5,y-28,1) || leaf_solid(p->layer,x+5,y-28,1))) {
                target = (y+1)*Q;
                p->vy = 0;
                break;
            }
        }
        p->feet = target;
    }
    if (y > MAX_Y+HEIGHT+32) {
        restart(p);
        x = p->x/Q;
        y = p->feet/Q;
    }
    for (int i=0; i<RINGS && rings[2*i]<=x+14; i++) {
        if (!p->taken[i] && rings[2*i]>=x-14 && rings[2*i+1]>=y-36 && rings[2*i+1]<=y+5) {
            p->taken[i] = 1;
            p->count++;
        }
    }
    p->layer = layer_at(p->layer,x,y-17);
    p->ticks++;
    c->x = clamp(x-104,MAX_X);
    c->y = clamp(y-137,MAX_Y);
}
