#include "route_clock.h"
#include <float.h>
#include <math.h>

/* At most 2^(DBL_MANT_DIG-1) equal intervals guarantee neighboring samples
 * are distinguishable over a finite binary64 duration. Larger counts are
 * outside the numeric domain, not a quality/resource budget. */
_Static_assert(FLT_RADIX==2 && DBL_MANT_DIG==53,"Requires binary64 route time.");
#define ROUTE_CLOCK_MAX_DISTINCT_TICKS (UINT64_C(1)<<52U)

static bool clock_valid(const route_clock* clock)
{
    if(!clock || !isfinite(clock->duration_seconds) || clock->duration_seconds<=0 ||
        !clock->total_ticks || clock->total_ticks>ROUTE_CLOCK_MAX_DISTINCT_TICKS ||
        !isfinite(clock->step_seconds) || clock->step_seconds<=0)
        return false;
    return clock->step_seconds==clock->duration_seconds/(double)clock->total_ticks &&
        (double)(clock->total_ticks-1U)*clock->step_seconds<clock->duration_seconds;
}

bool route_clock_create(double duration,double max_step,route_clock* out)
{
    if(!out || !isfinite(duration) || duration<=0 || !isfinite(max_step) || max_step<=0)
        return false;
    const double count=fmax(1.0,ceil(duration/max_step));
    if(!isfinite(count) || count>(double)ROUTE_CLOCK_MAX_DISTINCT_TICKS)
        return false;
    uint64_t ticks=(uint64_t)count;
    double step=duration/(double)ticks;
    if(step>max_step)
    {
        if(ticks==ROUTE_CLOCK_MAX_DISTINCT_TICKS)return false;
        ++ticks;
        step=duration/(double)ticks;
    }
    const route_clock candidate={duration,step,ticks};
    if(!clock_valid(&candidate) || step>max_step)return false;
    *out=candidate;
    return true;
}

static double sample_unchecked(const route_clock* clock,uint64_t ticks)
{
    /* Preserve endpoint bit identity rather than trusting N*dt rounding. */
    return ticks==clock->total_ticks?clock->duration_seconds:(double)ticks*clock->step_seconds;
}

bool route_clock_sample(const route_clock* clock,uint64_t ticks,double* out)
{
    if(!out || !clock_valid(clock) || ticks>clock->total_ticks)return false;
    const double sample=sample_unchecked(clock,ticks);
    if(!isfinite(sample) || (ticks && !(sample>sample_unchecked(clock,ticks-1U))))return false;
    *out=sample;
    return true;
}

bool route_clock_target(const route_clock* clock,double elapsed,uint64_t* out)
{
    if(!out || !clock_valid(clock) || !isfinite(elapsed) || elapsed<0 ||
        elapsed>clock->duration_seconds)
        return false;
    /* Binary search actual sample times instead of rounding elapsed/dt.
     * This admits a tick exactly once even immediately on either side of
     * an interior sample; endpoint is representationally exact. */
    uint64_t lo=0,hi=clock->total_ticks;
    while(lo<hi)
    {
        const uint64_t mid=lo+(hi-lo)/2U+1U;
        if(sample_unchecked(clock,mid)<=elapsed)lo=mid;
        else hi=mid-1U;
    }
    *out=lo;
    return true;
}
