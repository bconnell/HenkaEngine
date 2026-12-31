#include "route_track.h"
#include <math.h>

static bool keys_valid(const route_track_key* keys,size_t n,uint64_t count,bool grade)
{
    if(!keys||!n||keys[0].tick!=1U||keys[n-1U].tick>count||
        (grade&&keys[n-1U].tick!=count))return false;
    const double angle=acos(-1.0)*.5;
    for(size_t i=0;i<n;++i)
        if(!isfinite(keys[i].value)||(i&&keys[i].tick<=keys[i-1U].tick)||
            (grade?fabs(keys[i].value)>angle:keys[i].value<=0))return false;
    return true;
}
bool route_track_validate(const route_track* t)
{
    return t&&t->tick_count&&t->tick_count<=(UINT64_C(1)<<52U)&&
        t->grade_count<=t->tick_count&&t->gear_count<=t->tick_count&&
        keys_valid(t->grade,t->grade_count,t->tick_count,true)&&
        keys_valid(t->gear,t->gear_count,t->tick_count,false);
}
static size_t predecessor(const route_track_key* keys,size_t count,uint64_t tick)
{
    size_t lo=0,hi=count;
    while(hi-lo>1U)
    {
        const size_t mid=lo+(hi-lo)/2U;
        if(keys[mid].tick<=tick)lo=mid;else hi=mid;
    }
    return lo;
}
bool route_track_sample(const route_track* t,uint64_t tick,double* grade,double* gear)
{
    /* Catalog performs complete validation once before publication; sample
     * only immutable admitted arrays. Defensive bounds remain per tick. */
    if(!t||!grade||!gear||!tick||tick>t->tick_count||!t->grade||!t->gear||
        !t->grade_count||!t->gear_count||t->grade[0].tick>tick||t->gear[0].tick>tick||
        t->grade[t->grade_count-1U].tick<tick)return false;
    const size_t i=predecessor(t->grade,t->grade_count,tick),j=predecessor(t->gear,t->gear_count,tick);
    const route_track_key a=t->grade[i];
    double g=a.value,ratio=t->gear[j].value;
    if(tick!=a.tick)
    {
        if(i+1U>=t->grade_count)return false;
        const route_track_key b=t->grade[i+1U];
        if(tick<a.tick||tick>b.tick||b.tick<=a.tick)return false;
        g=a.value+(b.value-a.value)*(double)(tick-a.tick)/(double)(b.tick-a.tick);
    }
    if(!isfinite(g)||fabs(g)>acos(-1.0)*.5||!isfinite(ratio)||ratio<=0)return false;
    *grade=g;*gear=ratio;return true;
}
