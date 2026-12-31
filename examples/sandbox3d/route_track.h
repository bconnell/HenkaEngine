#ifndef HENKA_ROUTE_OPERATING_TRACK_H
#define HENKA_ROUTE_OPERATING_TRACK_H
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

typedef struct route_track_key {uint64_t tick;double value;} route_track_key;
/* Explicit admitted route tick domain. Grade interpolation is linear in
 * absolute tick index; gear changes are piecewise-constant at authored
 * ticks. No implicit extrapolation, engine/gear selection, or path changes. */
typedef struct route_track {
    uint64_t tick_count;
    const route_track_key* grade;size_t grade_count;
    const route_track_key* gear;size_t gear_count;
} route_track;
bool route_track_validate(const route_track*);
bool route_track_sample(const route_track*,uint64_t tick,double* grade_radians,double* gear_ratio);
#endif
