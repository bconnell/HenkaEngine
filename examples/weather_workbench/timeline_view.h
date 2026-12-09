#ifndef HENKA_WEATHER_TIMELINE_VIEW_H
#define HENKA_WEATHER_TIMELINE_VIEW_H

#include <stdint.h>

/* The last representable loop tick precedes the seam, which maps to zero.
 * This is a view projection, never an authored duration or a clock. */
static inline uint64_t weather_timeline_last_tick(uint64_t last_key, uint64_t loop_period)
{
    return loop_period != 0U ? loop_period - 1U : last_key;
}

#define WEATHER_TIMELINE_STEPS UINT32_C(1024)

static inline uint64_t weather_timeline_tick(uint64_t last, uint32_t step)
{
    if (step >= WEATHER_TIMELINE_STEPS) return last;
    /* Quotient and remainder decomposition avoids overflowing last * step. */
    return (last / WEATHER_TIMELINE_STEPS) * step +
        ((last % WEATHER_TIMELINE_STEPS) * step) / WEATHER_TIMELINE_STEPS;
}

#endif
