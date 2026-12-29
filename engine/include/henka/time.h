#ifndef HENKA_TIME_H
#define HENKA_TIME_H

#include <stdbool.h>
#include <stdint.h>
#include <henka/result.h>

typedef struct henka_time_state
{
    double delta_seconds;
    double total_seconds;
    double last_tick_seconds;
    uint64_t frame_index;
    bool initialized;
} henka_time_state;

/* Exact portable conversion for the native monotonic counter. No wall
 * clock fallback is admitted to this API; a failure leaves out zero. */
henka_result henka_time_counter_to_nanoseconds(uint64_t counter,uint64_t frequency,uint64_t* out);
henka_result henka_time_monotonic_now_ns(uint64_t* out);

void henka_time_reset(henka_time_state* state);
void henka_time_tick(henka_time_state* state);

#endif
