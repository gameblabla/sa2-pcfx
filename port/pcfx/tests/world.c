#include <assert.h>
#include "world.h"

static unsigned short bat[8192];
static unsigned writes;

static void put(unsigned address, unsigned value)
{
    assert(address < 8192);
    bat[address] = value;
    writes++;
}

static void put_run(unsigned address, int step, const unsigned short *data, int count)
{
    for (; count--; address += step) put(address, *data++);
}

static void check(int x, int y)
{
    writes = 0;
    update(x,y);
    for (int j=y/8-1; j<y/8-1+ROWS; j++) {
        for (int i=x/8-1; i<x/8-1+COLS; i++) {
            int addr = (j&63)*64+(i&63);
            assert(bat[addr] == cell(Map_zone_1_act_1_fg0,i,j));
            assert(bat[4096+addr] == cell(Map_zone_1_act_1_fg1,i,j));
            for (int k=0; k<2; k++) {
                assert(world_tiles[k][addr] == (bat[4096*k+addr] & 4095));
                assert(!(world_cover[addr] >> k)); // leaf.h has no cover bits
            }
        }
    }
}

int main(void)
{
    check(0,0);
    check(7,7);
    assert(!writes);
    check(8,8);
    assert(writes <= 2*(ROWS+COLS));
    for (int x=0; x<=MAX_X; x+=23) check(x,x/8);
    check(MAX_X, MAX_Y);
    check(0, MAX_Y);
    check(MAX_X, 0);
    for (int x=MAX_X; x>=0; x-=13) check(x,535);
    check(0,0);
}
