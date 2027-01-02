#ifndef HENKA_RENDERER_EXPOSURE_POLICY_H
#define HENKA_RENDERER_EXPOSURE_POLICY_H

#include <stdbool.h>
#include <stddef.h>

/* Renderer-internal metering/adaptation foundation. These values describe
 * an artistic eye-response approximation, not calibrated human vision.
 * The current manual exposure contract remains [-16,+16] stops. */
typedef struct henka_exposure_policy
{
    float key_luminance;
    float minimum_stops;
    float maximum_stops;
    float brighten_half_life_seconds;
    float darken_half_life_seconds;
} henka_exposure_policy;

typedef struct henka_exposure_meter_layout
{
    size_t levels;
    size_t texels;
    size_t texture_bytes; /* R32F reduction levels + two R32F adaptation texels */
} henka_exposure_meter_layout;

henka_exposure_policy henka_exposure_policy_default(void);
bool henka_exposure_policy_is_valid(const henka_exposure_policy* policy);
/* 4x4-base reduction uses every input texel; it reduces dispatch and
 * intermediate resource work compared with a dyadic chain, not fidelity.
 * Odd extents integrate exactly overlapping pixel areas. */
#define HENKA_EXPOSURE_REDUCTION_FACTOR 4
static inline int henka_exposure_meter_next_extent(int extent)
{
    return extent<=0?0:(extent>HENKA_EXPOSURE_REDUCTION_FACTOR?
        extent/HENKA_EXPOSURE_REDUCTION_FACTOR:1);
}
/* First reduction is max(1,floor(source/4)) along each axis, even for
 * 1x1. Repeat through 1x1. No allocation, no fixed level cap. Returns
 * exact pixel storage only, excluding driver/framebuffer overhead. */
bool henka_exposure_meter_requirements(int width,int height,henka_exposure_meter_layout* out);
/* The lowest meterable luminance is derived from the key and maximum
 * permitted gain; no arbitrary black epsilon is needed. Policy key,
 * derived floor and half-lives must be representable as positive NORMAL
 * single-precision values on implementations that flush denormals. */
bool henka_exposure_meter_floor(const henka_exposure_policy* policy,float* out);
bool henka_exposure_log_luminance(const henka_exposure_policy* policy,
    float red,float green,float blue,float* out);
bool henka_exposure_target_stops(const henka_exposure_policy* policy,float mean_log_luminance,float* out);
/* Caller owns prior state and elapsed time. No implicit time/camera/scene
 * changes. Use the explicit previous value to preserve a cut/reset policy.
 * Repeated steps compose for constant target and rate. Invalid inputs leave
 * output storage untouched. */
bool henka_exposure_adapt(const henka_exposure_policy* policy,float previous_stops,
    float mean_log_luminance,float elapsed_seconds,float* out);
/* Manual mode ignores any stale automatic value and returns the authored
 * stops exactly. Automatic compensation is intentionally not wired into
 * tone/history/UI yet; this pure composition defines no camera ownership. */
bool henka_exposure_compose_manual(bool enabled,float manual_stops,float adapted_stops,float* out);

#endif
