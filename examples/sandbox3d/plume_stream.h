#ifndef HENKA_PLUME_STREAM_RESEARCH_H
#define HENKA_PLUME_STREAM_RESEARCH_H
#include "moist_plume.h"
#include <stddef.h>
#include <stdint.h>
typedef struct plume_vec3 {double x,y,z;} plume_vec3;
typedef struct plume_stream_desc {
    double fixed_tick_seconds;
    uint64_t ticks_per_emission, lifetime_ticks;
    double drag_per_second, entrainment_per_second;
    double turbulence_velocity_fraction; /* authored jet fluctuation, [0,1] */
} plume_stream_desc;
typedef struct plume_particle {
    plume_vec3 position,velocity;
    uint64_t age_ticks;
    double initial_dry_mass_kg, temperature_c, water_per_dry_kg;
    double liquid_mass_kg, radius_m;
} plume_particle;
typedef struct plume_stream {
    plume_stream_desc desc;
    plume_particle* particles;
    plume_particle* staging;
    size_t capacity,count;
    uint64_t ticks_since_emit,emitted_count,expired_count;
    double pending_dry_kg,pending_water_kg,pending_enthalpy_j;
    plume_vec3 pending_momentum;
    plume_vec3 pending_position_moment, pending_relative_jet_momentum;
    double emitted_dry_kg,expired_dry_kg;
} plume_stream;
/* Caller chooses numerical resolution and lifetime, and supplies measured
 * capacity for both live and staging buffers. No frame-dependent particle count
 * change or silent admission loss; one transaction per fixed tick. */
/* capacity is live slots; bytes covers both equally sized buffers. */
bool plume_stream_required_capacity(const plume_stream_desc* desc,size_t* capacity,size_t* bytes);
bool plume_stream_initialize(const plume_stream_desc* desc,plume_particle* supplied,size_t supplied_count,plume_stream* stream);
/* SI units. Direction must be normalized by caller; rejected inputs leave state untouched.
 * The one-tick deterministic update assumes constant ambient/source/wind over that tick.
 * Particle radius is equivalent mixed-gas sphere; visual optical mapping is separate. */
bool plume_stream_tick(plume_stream* stream,const moist_plume_atmosphere* air,
    const moist_plume_source* source,plume_vec3 tailpipe,plume_vec3 direction,plume_vec3 wind);
/* Moving world-space source: emitter_velocity is the actual outlet velocity
 * (root translation plus angular lever-arm velocity). The exhaust jet is
 * relative to the outlet. Pending subinterval emissions are combined at their
 * mass-weighted outlet centroid; use one emission per tick for exact sampled
 * spatial origins. Air drag is solved relative to world wind. */
bool plume_stream_tick_moving(plume_stream* stream,const moist_plume_atmosphere* air,
    const moist_plume_source* source,plume_vec3 tailpipe,plume_vec3 direction,
    plume_vec3 emitter_velocity,plume_vec3 wind);
#endif
