#ifndef SANDBOX3D_PROJECT_ROUTE_TRAVEL_H
#define SANDBOX3D_PROJECT_ROUTE_TRAVEL_H

#include <henka/camera_path.h>
#include <henka/script.h>
#include <henka/scene_document.h>

typedef struct sandbox3d_route_travel_key sandbox3d_route_travel_key;
typedef struct sandbox3d_route_rig_heading sandbox3d_route_rig_heading;
typedef struct sandbox3d_route_rig_tilt sandbox3d_route_rig_tilt;
typedef struct sandbox3d_route_rig_adjustment sandbox3d_route_rig_adjustment;
typedef struct sandbox3d_route_rig_light sandbox3d_route_rig_light;
/* A visual-only rotation about an authored pivot. Both periodic motion
 * and path-speed indication share one declaration and ownership lease. */
typedef enum sandbox3d_route_rig_articulation_mode
{
    SANDBOX3D_ROUTE_RIG_PERIODIC=0,
    SANDBOX3D_ROUTE_RIG_SPEED_INDICATOR
} sandbox3d_route_rig_articulation_mode;
typedef struct sandbox3d_route_rig_articulation
{
    henka_scene_document_id document_id;
    henka_vec3 axis;
    float radians;
    sandbox3d_route_rig_articulation_mode mode;
    double parameter; /* period seconds, or full-scale path units/second */
} sandbox3d_route_rig_articulation;
typedef struct sandbox3d_route_visual_rig sandbox3d_route_visual_rig;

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
    henka_scene_document_id rig_root;
    bool rig_offset_declared;
    henka_vec3 rig_offset;
    sandbox3d_route_rig_heading* rig_headings;
    size_t rig_heading_count,rig_heading_capacity;
    sandbox3d_route_rig_tilt* rig_tilts;
    size_t rig_tilt_count,rig_tilt_capacity;
    sandbox3d_route_rig_adjustment* rig_adjustments;
    size_t rig_adjustment_count,rig_adjustment_capacity;
    sandbox3d_route_rig_light* rig_lights;
    size_t rig_light_count,rig_light_capacity;
    sandbox3d_route_rig_articulation* rig_articulations;
    size_t rig_articulation_count,rig_articulation_capacity;
} sandbox3d_route_travel;

/* Handles condition_scope=scene|project and
 * travel.key.<ordinal>=seconds,x,y,z,yaw,pitch,roll,linear|ease|continuous, and
 * travel.entry_seconds=<positive decimal> for a continuous live entry.
 * Optional complete travel.rig.tilt.<ordinal>=pitch,roll declares local +X
 * pitch and +Z roll, composed after world +Y heading. Legacy paths omit it.
 * travel.rig.articulation.<document-id>=axis-x,axis-y,axis-z,sweep-radians,period-seconds
 * declares an independently mounted visual joint, starting at authored rest.
 * travel.rig.speed_indicator.<document-id>=axis-x,axis-y,axis-z,sweep-radians,full-scale-units-per-second
 * uses the analytic rigid-root path speed, not physical vehicle telemetry.
 * Ordinals are zero-based canonical decimal; angles are radians. Ordered
 * validation occurs after all fields have been collected, so manifest field
 * order is immaterial. Unrelated existing route fields return handled=false.
 * Malformed aliases within our namespaces are handled and rejected. */
/* Shared strict C-locale decimal tuple parser for authored route data.
 * Exactly count fields separated by commas; no whitespace, nonfinites,
 * underflow-to-zero or trailing data. No changes to out on rejection. */
henka_result sandbox3d_route_parse_decimal_list(const char* text,double* out,size_t count);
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
/* Exact final time of an already validated declared entry path, including
 * the explicit entry interval if present. */
henka_result sandbox3d_route_travel_entry_duration(const sandbox3d_route_travel*,double*);
henka_result sandbox3d_route_travel_compile_entry(const sandbox3d_route_travel* declaration,
    const henka_camera* live_camera,henka_camera_path** out_path);

typedef struct sandbox3d_route_motion_vec3 { double x,y,z; } sandbox3d_route_motion_vec3;
typedef struct sandbox3d_route_point_motion
{
    henka_vec3 position,direction;
    sandbox3d_route_motion_vec3 root_velocity,point_velocity,angular_velocity;
    double root_speed,yaw_radians_per_second;
} sandbox3d_route_point_motion;
/* Sample an arbitrary rigid-root local point and axis at the same absolute
 * heading path time as the visual rig. Position is the actual transformed
 * point; velocity includes the angular lever arm. No allocations or scene
 * publication. On failure the output is unchanged. */
henka_result sandbox3d_route_path_point_motion(const henka_camera_path* heading,
    henka_transform initial,henka_vec3 seat_offset,henka_vec3 local_point,henka_vec3 local_axis,
    double elapsed,sandbox3d_route_point_motion* out);

/* Optional visual rig: canonical root, root-local seat offset and one
 * independent world +Y rotation heading per existing path key, optionally
 * with a complete local pitch/roll track composed as Y-X-Z. The same
 * native sampler supplies heading timing; no physical movement authority. */
/* Optional existing enabled spotlight slots. Exact authored/Play
 * descriptor identity is required before the live pose lease begins. */
henka_result sandbox3d_route_visual_rig_validate_light_sources(const sandbox3d_route_travel* declaration,
    const henka_scene* authored,const henka_scene* live);
henka_result sandbox3d_route_visual_rig_begin(const sandbox3d_route_travel* declaration,
    henka_scene* scene,henka_entity root,const henka_camera* live_camera,sandbox3d_route_visual_rig** out);
/* The host resolves the immutable document IDs through its owned bridge.
 * Bindings use declaration order and must be unique direct descendants
 * of the validated visual-only root; no unmanaged live entity is accepted. */
henka_result sandbox3d_route_visual_rig_begin_articulated(const sandbox3d_route_travel* declaration,
    henka_scene* scene,henka_entity root,const henka_entity* joints,size_t joint_count,
    const henka_camera* live_camera,sandbox3d_route_visual_rig** out);
henka_result sandbox3d_route_visual_rig_validate(const sandbox3d_route_visual_rig* rig);
/* Read-only fixed-time sample of the actual admitted visual-rig path.
 * Validates the live ownership lease without publishing a pose. */
henka_result sandbox3d_route_visual_rig_sample_point_motion(const sandbox3d_route_visual_rig* rig,
    henka_vec3 local_point,henka_vec3 local_axis,double elapsed,sandbox3d_route_point_motion* out);
bool sandbox3d_route_visual_rig_has_adjustment(const sandbox3d_route_visual_rig* rig);
henka_result sandbox3d_route_visual_rig_filter_camera(const void* context,double elapsed,
    const henka_camera* base,henka_camera_path_pose* out);
henka_result sandbox3d_route_visual_rig_apply(sandbox3d_route_visual_rig* rig,
    const henka_camera* camera,double elapsed);
/* Restores exact original root pose only while the complete lease still
 * owns its hierarchy. Destroy releases storage, never mutates the scene. */
henka_result sandbox3d_route_visual_rig_restore(sandbox3d_route_visual_rig* rig);
void sandbox3d_route_visual_rig_destroy(sandbox3d_route_visual_rig* rig);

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
