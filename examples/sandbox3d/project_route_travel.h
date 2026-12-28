#ifndef SANDBOX3D_PROJECT_ROUTE_TRAVEL_H
#define SANDBOX3D_PROJECT_ROUTE_TRAVEL_H

#include <henka/camera_path.h>
#include <henka/script.h>

typedef struct sandbox3d_route_travel_key sandbox3d_route_travel_key;

/* Zero initialization is the legacy local-State, immediate route. Only
 * explicit authored fields change it. The parsed descriptor owns its keys. */
typedef struct sandbox3d_route_travel
{
    bool scope_declared;
    bool project_condition;
    bool entry_declared;
    double entry_seconds;
    sandbox3d_route_travel_key* keys;
    size_t key_count, key_capacity;
} sandbox3d_route_travel;

/* Handles condition_scope=scene|project and
 * travel.key.<ordinal>=seconds,x,y,z,yaw,pitch,roll,linear|ease, and
 * travel.entry_seconds=<positive decimal> for a continuous live entry.
 * Ordinals are zero-based canonical decimal; angles are radians. Ordered
 * validation occurs after all fields have been collected, so manifest field
 * order is immaterial. Unrelated existing route fields return handled=false.
 * Malformed aliases within our namespaces are handled and rejected. */
henka_result sandbox3d_route_travel_field(sandbox3d_route_travel* declaration,
    const char* field,const char* value,bool* handled);
void sandbox3d_route_travel_dispose(sandbox3d_route_travel* declaration);

/* Compile an immutable native camera path. No travel declarations produce
 * NULL; a declared travel requires at least two distinct positions and
 * positive duration (no automatic route without actual travel). Failure
 * preserves the declaration and output; caller owns a successful path. */
henka_result sandbox3d_route_travel_compile(const sandbox3d_route_travel* declaration,
    henka_camera_path** out_path);

/* Runtime compile from the actual source camera. With entry_seconds, the
 * sampled path starts exactly at that live pose and eases to authored key
 * zero at the declared time; later authored times shift without a snap.
 * Without entry_seconds an exact matching start pose is mandatory. Failure
 * preserves the camera/declaration/output; no authority or scene is changed. */
henka_result sandbox3d_route_travel_compile_entry(const sandbox3d_route_travel* declaration,
    const henka_camera* live_camera,henka_camera_path** out_path);

/* Project mode authorizes the existing condition identity/key as a source
 * scene requester, not a raw project identity. The host must supply the
 * source scene's validated grant array, never a destination/unscoped grant.
 * Scene mode preserves the existing local validation/evaluation path. */
henka_result sandbox3d_route_travel_validate_condition(
    const sandbox3d_route_travel* declaration,bool project_enabled,
    const henka_script_project_state_grant* source_grants,size_t source_grant_count,
    henka_script_state_identity requester,uint32_t requester_key,
    henka_script_state_value_type expected);

/* Evaluate explicit project mode from the current authoritative live store.
 * Missing or unequal values are denied (including a missing expected false).
 * Type/grant errors fail closed. This is a read-only admission predicate, not
 * a receipt, route activation, project mutation, or substitute local flag.
 * Re-evaluate after F/OnInteract and at the final rendered travel boundary. */
henka_result sandbox3d_route_travel_project_condition(
    const sandbox3d_route_travel* declaration,bool project_enabled,
    const henka_script_project_state_grant* source_grants,size_t source_grant_count,
    const henka_script_state_store* project_state,
    henka_script_state_identity requester,uint32_t requester_key,
    henka_script_state_value expected,bool* allowed);

#endif
