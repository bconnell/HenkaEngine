#ifndef HENKA_PLAY2D_CLOCK_H
#define HENKA_PLAY2D_CLOCK_H
#include <henka/scene_document2d.h>
#include <math.h>

#define PLAY2D_MAX_CATCHUP 8U
#define PLAY2D_TICK_SECONDS (1.0/(double)HENKA_PLAY2D_HZ)
typedef struct play2d_clock {
    double accumulator;
    bool jump_pending;
} play2d_clock;

/* Clamp only the backlog, preserving the pending input edge until the first
 * successful tick. Discarded time is reported to the application. */
static inline bool play2d_clock_offer(play2d_clock* clock,double elapsed,bool jump,double* dropped)
{
    const double maximum=PLAY2D_MAX_CATCHUP*PLAY2D_TICK_SECONDS;
    if (!clock || !dropped || !isfinite(elapsed) || elapsed<0.0 ||
        !isfinite(clock->accumulator) || clock->accumulator<0.0 || clock->accumulator>maximum)
        return false;
    const double room=maximum-clock->accumulator;
    const double used=fmin(room,elapsed);
    *dropped=elapsed-used;
    clock->accumulator=fmin(maximum,clock->accumulator+used);
    clock->jump_pending=clock->jump_pending || jump;
    return true;
}
static inline bool play2d_clock_ready(const play2d_clock* clock)
{
    return clock && clock->accumulator>=PLAY2D_TICK_SECONDS-1e-12;
}
static inline void play2d_clock_commit(play2d_clock* clock)
{
    if (!play2d_clock_ready(clock)) return;
    clock->accumulator=fmax(0.0,clock->accumulator-PLAY2D_TICK_SECONDS);
    clock->jump_pending=false;
}
#endif
