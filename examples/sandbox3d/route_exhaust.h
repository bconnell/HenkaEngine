#ifndef HENKA_ROUTE_EXHAUST_LOCAL_RESEARCH_H
#define HENKA_ROUTE_EXHAUST_LOCAL_RESEARCH_H

#include "project_route_travel.h"
#include "vehicle_exhaust.h"
#include "plume_stream.h"
#include "route_clock.h"

/* One source-scene, fixed-tick presentation timeline. The author supplies
 * the calibration, outlet basis, atmosphere and wind; the host supplies the
 * actual admitted route lease and gear/ignition at each tick. The thermal
 * state at entry is explicit (including after a prior scene). No story or
 * renderer authority, hidden engine selection, or allocations. */
typedef struct route_exhaust_config {
    vehicle_exhaust_desc vehicle;
    moist_plume_atmosphere atmosphere;
    plume_stream_desc plume;
    henka_vec3 local_outlet, local_axis;
    plume_vec3 wind;
} route_exhaust_config;

typedef struct route_exhaust_runtime {
    route_exhaust_config config;
    vehicle_exhaust_state thermal;
    plume_stream plume;
    uint64_t completed_ticks;
    double previous_root_speed;
    const sandbox3d_route_visual_rig* rig;
    route_clock clock; /* zero for independent unbounded diagnostic mode */
    double last_admitted_seconds;
    uint64_t unmet_wheel_ticks;
    double max_unmet_wheel_force_n;
} route_exhaust_runtime;

/* The caller owns the live rig and two-buffer parcel storage. They must
 * remain valid for this controller's lifetime. A failed initialization
 * leaves the output unchanged. */
bool route_exhaust_initialize(const route_exhaust_config*,const sandbox3d_route_visual_rig*,
    vehicle_exhaust_state initial_thermal,plume_particle* storage,size_t storage_count,
    route_exhaust_runtime* out);

/* Exactly one fixed step, including when engine is off. Both the thermal
 * state and active plume/clock commit, or neither does. No skipped ticks.
 * Route motion is sampled from the actual admitted rig; the caller decides
 * gear, ignition and actual road grade and handles scene-transition/cooldown
 * policy explicitly. Grade is not inferred from tiny camera-seat motion.  */
bool route_exhaust_tick(route_exhaust_runtime*,bool ignition,double gear_ratio,double road_grade_radians,
    vehicle_exhaust_output*,sandbox3d_route_point_motion*);

/* Timed cinematic controller: derive a uniform step <= requested step
 * from the exact admitted camera path duration. Callers must use the
 * resulting config to size storage and to set the authored lifetime. */
bool route_exhaust_prepare_timed_config(const route_exhaust_config*,double duration,
    route_exhaust_config*,route_clock*);
bool route_exhaust_initialize_timed(const route_exhaust_config*,const route_clock*,
    const sandbox3d_route_visual_rig*,vehicle_exhaust_state,plume_particle*,size_t,route_exhaust_runtime*);

typedef struct route_exhaust_tick_request {
    bool ignition;
    double gear_ratio,road_grade_radians;
} route_exhaust_tick_request;
typedef bool (*route_exhaust_tick_input_fn)(void*,const route_exhaust_runtime*,uint64_t,double,route_exhaust_tick_request*);
/* Admit all completed ticks up to the authoritative path time. Each tick
 * commits atomically. If input or physics rejects a tick, preceding
 * committed ticks remain intact and a retry resumes exactly at the failed
 * tick; the caller must not claim completion or publish a final frame.
 * latest output and performed count are updated only after committed ticks. */
bool route_exhaust_advance_to(route_exhaust_runtime*,double elapsed,route_exhaust_tick_input_fn,
    void*,vehicle_exhaust_output*,sandbox3d_route_point_motion*,uint64_t* performed);
#endif
