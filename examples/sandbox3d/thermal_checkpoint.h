#ifndef HENKA_VEHICLE_THERMAL_CHECKPOINT_H
#define HENKA_VEHICLE_THERMAL_CHECKPOINT_H
#include "vehicle_exhaust.h"
#include <henka/script_state.h>

/* One explicit vehicle identity reserved exclusively to the native physical
 * controller. Initial wall temperature is an authored migration policy
 * for a genuinely absent record; never inferred from older saves. */
typedef struct thermal_binding {
    henka_script_state_identity identity;
    uint32_t key;
    double initial_wall_c;
} thermal_binding;

typedef struct thermal_lease {
    thermal_binding binding;
    vehicle_exhaust_state original;
    bool active;
} thermal_lease;

/* Validate the complete catalog without creating missing state; unknown
 * restored native float64 records, wrong types and duplicates fail closed. */
henka_result thermal_validate_catalog(const thermal_binding*,size_t,const henka_script_state_store*);
/* Reserve the record before Play on a candidate store; the caller publishes
 * that candidate only after every owning manifest/lifecycle gate admits it. */
henka_result thermal_prepare(const thermal_binding*,henka_script_state_store*);
/* Open an exact value lease and publish only if the target store (or its
 * independently staged clone) still holds those exact original bits. */
henka_result thermal_checkout(const thermal_binding*,const henka_script_state_store*,thermal_lease*);
henka_result thermal_commit(thermal_lease*,henka_script_state_store*,vehicle_exhaust_state);
/* Analytic cooling over explicitly admitted active game time. No offline
 * wall clock elapsed, no synthesized heating when ignition is absent. */
henka_result thermal_cool(thermal_lease*,henka_script_state_store*,const vehicle_exhaust_desc*,
    const moist_plume_atmosphere*,double seconds);
#endif
