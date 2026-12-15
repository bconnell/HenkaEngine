#include "play_clock.h"
#include <stdio.h>
#define CHECK(x) do {if (!(x)) {fprintf(stderr,"line %d: %s\n",__LINE__,#x);return 1;}} while (0)
int main(void)
{
    play2d_clock c={0};
    double dropped=99;
    CHECK(play2d_clock_offer(&c,PLAY2D_TICK_SECONDS/2,true,&dropped) && dropped==0);
    CHECK(!play2d_clock_ready(&c) && c.jump_pending);
    CHECK(play2d_clock_offer(&c,PLAY2D_TICK_SECONDS/2,false,&dropped) && play2d_clock_ready(&c) && c.jump_pending);
    CHECK(play2d_clock_offer(&c,1.0,false,&dropped) && dropped>0.8 && c.jump_pending);
    unsigned ticks=0;
    while (play2d_clock_ready(&c)) {play2d_clock_commit(&c);++ticks;CHECK(ticks<=PLAY2D_MAX_CATCHUP);}
    CHECK(ticks==PLAY2D_MAX_CATCHUP && !c.jump_pending && c.accumulator<1e-10);
    c=(play2d_clock){0};
    for (unsigned i=0;i<12000U;++i)
    {
        CHECK(play2d_clock_offer(&c,1.0/120.0,false,&dropped) && dropped==0);
        if (play2d_clock_ready(&c)) {++ticks;play2d_clock_commit(&c);}
    }
    CHECK(ticks==PLAY2D_MAX_CATCHUP+6000U);
    c.jump_pending=true;const double before=c.accumulator;dropped=77;
    CHECK(!play2d_clock_offer(&c,NAN,false,&dropped) && c.accumulator==before && c.jump_pending && dropped==77);
    CHECK(!play2d_clock_offer(&c,-1.0,false,&dropped) && c.accumulator==before && c.jump_pending);
    puts("2D Play clock: bounded catch-up, fractional input timing, retained edge and invalid elapsed rejection");
    return 0;
}
