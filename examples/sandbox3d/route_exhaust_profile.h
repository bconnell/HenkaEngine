#ifndef HENKA_ROUTE_EXHAUST_PROFILE_H
#define HENKA_ROUTE_EXHAUST_PROFILE_H
#include "route_exhaust.h"
#include "route_track.h"
#include "thermal_checkpoint.h"
#include "plume_render.h"

/* Read-only explicitly authored profile. Loaded only with the route's
 * authoritative duration and source root; any missing/unknown field fails
 * admission. The source-authorship verification receipt is separate. */
typedef struct route_exhaust_profile {
    thermal_binding thermal;
    route_exhaust_config config;
    route_clock clock;
    route_track track;
    plume_render_desc optics;
    moist_plume_atmosphere parked_air;
    bool ignition_on_travel;
    route_track_key* grades;
    route_track_key* gears;
} route_exhaust_profile;
henka_result route_exhaust_profile_load(const char* project_root,const char* relative_path,
    double expected_duration,route_exhaust_profile** out);
void route_exhaust_profile_destroy(route_exhaust_profile*);
#endif
