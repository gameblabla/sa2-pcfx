#include <assert.h>
#include "play.h"

static void put(unsigned address, unsigned value) { (void)address; (void)value; }

int main(void)
{
    Player p;
    Controls c = {0};
    restart(&p);
    assert(!solid(96,671,0) && solid(96,672,0));
    for (int i=0; i<200; i++) {
        read_controls(&c, i<60 ? JOY_RIGHT : i>=70 && i<90 ? JOY_I : 0);
        simulate(&p, &c);
        if (i==90) assert(!p.grounded && p.feet/Q<600);
    }
    assert(p.grounded && p.x/Q==768 && p.feet/Q==688 && p.count==1);
    read_controls(&c,JOY_RUN | JOY_LEFT);
    simulate(&p,&c);
    assert(c.paused && p.ticks==200 && p.vx==0);
    read_controls(&c,0);
    read_controls(&c,JOY_RUN | JOY_III);
    simulate(&p,&c);
    assert(!c.paused && p.x/Q==96 && p.count==0);
    for (int i=0; i<RINGS; i++) assert(!p.taken[i]);
    pan(&c,MAX_X,MAX_Y);
    update(c.x,c.y);
}
