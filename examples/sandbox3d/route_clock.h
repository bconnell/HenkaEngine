#ifndef HENKA_ROUTE_EXHAUST_CLOCK_H
#define HENKA_ROUTE_EXHAUST_CLOCK_H
#include <stdbool.h>
#include <stdint.h>

/* Per-route uniform numerical resolution: no step exceeds the authored
 * maximum spacing. The integer count is derived from actual route duration,
 * so the final fixed step ends at exactly the authoritative route endpoint.
 * Sampling and target lookup neither mutate the clock nor allocate. */
typedef struct route_clock {
    double duration_seconds;
    double step_seconds;
    uint64_t total_ticks;
} route_clock;

bool route_clock_create(double duration_seconds,double max_step_seconds,route_clock*);
bool route_clock_sample(const route_clock*,uint64_t completed_ticks,double* seconds);
/* Last admitted tick at or before the authoritative elapsed path time.
 * The host advances every unprocessed tick up to this count; backwards or
 * out-of-domain input is a host error, never an excuse to skip work. */
bool route_clock_target(const route_clock*,double elapsed_seconds,uint64_t* ticks);
#endif
