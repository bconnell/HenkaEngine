#ifndef SANDBOX3D_PROJECT_EXHAUST_PLAYER_H
#define SANDBOX3D_PROJECT_EXHAUST_PLAYER_H
#include "project_routes.h"
#include <henka/time.h>
#include <henka/engine.h>

/* One application-owned physical controller. Catalog and engine outlive it;
 * scene particles are transient, only exact reserved thermal values persist. */
typedef struct sandbox3d_project_exhaust_player {
    const sandbox3d_project_routes* catalog;
    henka_shader* shader;
    thermal_lease* parked_leases;
    vehicle_exhaust_state* parked_next;
    uint64_t parked_sample;
    bool parked_anchored;
    const route_exhaust_profile* active;
    thermal_lease thermal;
    route_exhaust_runtime runtime;
    plume_particle* particles;
    plume_render* render;
    bool final_reported;
} sandbox3d_project_exhaust_player;
henka_result sandbox3d_project_exhaust_initialize(sandbox3d_project_exhaust_player*,henka_engine*,
    const sandbox3d_project_routes*,henka_script_state_store*,bool check);
void sandbox3d_project_exhaust_pause(sandbox3d_project_exhaust_player*);
henka_result sandbox3d_project_exhaust_parked_now(sandbox3d_project_exhaust_player*,henka_script_state_store*);
henka_result sandbox3d_project_exhaust_begin(sandbox3d_project_exhaust_player*,henka_engine*,henka_scene*,
    const route_exhaust_profile*,const sandbox3d_route_visual_rig*,henka_script_state_store*,double duration);
henka_result sandbox3d_project_exhaust_advance(sandbox3d_project_exhaust_player*,double elapsed,
    const henka_camera*,bool diagnostic);
henka_result sandbox3d_project_exhaust_release(sandbox3d_project_exhaust_player*,henka_script_state_store*);
void sandbox3d_project_exhaust_destroy_retired(sandbox3d_project_exhaust_player*);
#endif
