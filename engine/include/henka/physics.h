#ifndef HENKA_PHYSICS_H
#define HENKA_PHYSICS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <henka/camera.h>
#include <henka/math.h>
#include <henka/result.h>
#include <henka/scene.h>

typedef struct henka_physics_world henka_physics_world;
typedef uint32_t henka_physics_body_id;
typedef uint32_t henka_physics_joint_id;
#define HENKA_INVALID_PHYSICS_JOINT_ID ((henka_physics_joint_id)0)
#define HENKA_PHYSICS_MAX_JOINTS 64U
#define HENKA_PHYSICS_JOINT_ITERATIONS 16U

#define HENKA_INVALID_PHYSICS_BODY_ID ((henka_physics_body_id)0)
#define HENKA_PHYSICS_ALL_LAYERS UINT32_MAX
#define HENKA_PHYSICS_MAX_TRIANGLE_MESH_VERTICES 65536U
#define HENKA_PHYSICS_MAX_TRIANGLE_MESH_INDICES 196608U

typedef enum henka_physics_body_type
{
    HENKA_PHYSICS_BODY_STATIC = 0,
    HENKA_PHYSICS_BODY_DYNAMIC,
    HENKA_PHYSICS_BODY_KINEMATIC
} henka_physics_body_type;

typedef enum henka_physics_shape_type
{
    HENKA_PHYSICS_SHAPE_SPHERE = 0,
    HENKA_PHYSICS_SHAPE_BOX,
    HENKA_PHYSICS_SHAPE_PLANE,
    HENKA_PHYSICS_SHAPE_HEIGHTFIELD,
    HENKA_PHYSICS_SHAPE_CAPSULE,
    HENKA_PHYSICS_SHAPE_TRIANGLE_MESH,
    HENKA_PHYSICS_SHAPE_ORIENTED_BOX,
    HENKA_PHYSICS_SHAPE_COMPOUND
} henka_physics_shape_type;

typedef enum henka_physics_event_type
{
    HENKA_PHYSICS_EVENT_COLLISION_ENTER = 0,
    HENKA_PHYSICS_EVENT_COLLISION_STAY,
    HENKA_PHYSICS_EVENT_COLLISION_EXIT,
    HENKA_PHYSICS_EVENT_TRIGGER_ENTER,
    HENKA_PHYSICS_EVENT_TRIGGER_STAY,
    HENKA_PHYSICS_EVENT_TRIGGER_EXIT
} henka_physics_event_type;

typedef struct henka_physics_material
{
    float restitution;
    float static_friction;
    float dynamic_friction;
    float linear_damping;
    float angular_damping;
} henka_physics_material;

#define HENKA_PHYSICS_MAX_COMPOUND_PARTS 8U
/* A compound is a union of spheres and oriented boxes. Child positions
 * and rotations are local to the parent; the parent must have positive
 * uniform scale. Child dimensions are unscaled local dimensions.
 * All parts share the body's filters, trigger policy and material.
 * The volume-weighted center must be the parent origin. Overlap is
 * permitted geometrically; mass is distributed by additive part volume. */
typedef struct henka_physics_compound_part
{
    henka_physics_shape_type shape;
    henka_vec3 position;
    henka_quat rotation;
    henka_vec3 half_extents;
    float radius;
} henka_physics_compound_part;

typedef struct henka_physics_collider_desc
{
    henka_physics_shape_type shape;
    henka_vec3 offset;
    union
    {
        struct
        {
            float radius;
        } sphere;
        struct
        {
            float radius;
            float half_height;
        } capsule;
        struct
        {
            henka_vec3 half_extents;
        } box;
        struct
        {
            henka_vec3 normal;
            float offset;
        } plane;
        struct
        {
            uint32_t samples_x;
            uint32_t samples_z;
            float cell_spacing;
            int32_t* heights_millimeters;
            henka_vec3 origin;
        } heightfield;
        struct
        {
            const henka_vec3* vertices;
            uint32_t vertex_count;
            const uint32_t* indices;
            uint32_t index_count;
        } triangle_mesh;
        struct
        {
            uint32_t count;
            henka_physics_compound_part parts[HENKA_PHYSICS_MAX_COMPOUND_PARTS];
        } compound;
    } data;
    bool is_trigger;
    uint32_t layer;
    uint32_t mask;
} henka_physics_collider_desc;

typedef struct henka_physics_body_desc
{
    henka_physics_body_type type;
    henka_transform transform;
    float mass;
    henka_vec3 linear_velocity;
    henka_vec3 angular_velocity;
    henka_physics_material material;
    henka_physics_collider_desc collider;
    /* The scene is borrowed. A linked physics body keeps its scene link valid
     * until the body is destroyed; destroying the scene first retires its
     * contents and defers final scene storage release until then. */
    henka_scene* linked_scene;
    henka_entity linked_entity;
} henka_physics_body_desc;

typedef struct henka_physics_body_state
{
    henka_physics_body_id id;
    henka_physics_body_type type;
    henka_transform transform;
    henka_transform initial_transform;
    float mass;
    henka_vec3 linear_velocity;
    henka_vec3 angular_velocity;
    henka_physics_material material;
    henka_physics_collider_desc collider;
    /* A destroyed linked scene is reported as an absent link. */
    henka_scene* linked_scene;
    henka_entity linked_entity;
    bool colliding;
    bool grounded;
} henka_physics_body_state;

typedef enum henka_physics_joint_type
{
    HENKA_PHYSICS_JOINT_DISTANCE=0,
    HENKA_PHYSICS_JOINT_SPRING,
    HENKA_PHYSICS_JOINT_FIXED,
    HENKA_PHYSICS_JOINT_HINGE,
    HENKA_PHYSICS_JOINT_SLIDER
} henka_physics_joint_type;

/* Anchors are unscaled body-local offsets from the body origin. The axis
 * is a unit world-space direction at creation, captured in both local
 * frames. Distance/spring use rest_length; spring additionally uses
 * stiffness and damping. Slider limits are signed along the captured
 * axis; a disabled limit leaves the axial degree of freedom unconstrained.
 * Fixed and slider preserve the relative rotation at creation. */
typedef struct henka_physics_joint_desc
{
    henka_physics_joint_type type;
    henka_physics_body_id body_a,body_b;
    henka_vec3 anchor_a,anchor_b,axis;
    float rest_length,stiffness,damping;
    bool limits_enabled;
    float lower_limit,upper_limit;
} henka_physics_joint_desc;

typedef struct henka_physics_joint_state
{
    henka_physics_joint_id id;
    henka_physics_joint_desc desc;
    henka_vec3 axis_a,axis_b;
    henka_quat relative_rotation;
} henka_physics_joint_state;

/* Runtime joints are world owned, ordered by stable never-reused IDs.
 * Destroying either endpoint removes incident joints. Reset retains the
 * authored runtime configuration. At least one endpoint must be dynamic.
 * Joints do not change collision filters. */
/* Pure parameter validation; endpoint lifetime/type checks occur at creation. */
henka_result henka_physics_joint_validate_desc(const henka_physics_joint_desc* desc);
henka_result henka_physics_joint_create(henka_physics_world* world,
    const henka_physics_joint_desc* desc,henka_physics_joint_id* out_joint);
henka_result henka_physics_joint_destroy(henka_physics_world* world,henka_physics_joint_id joint);
henka_result henka_physics_joint_get_state(const henka_physics_world* world,
    henka_physics_joint_id joint,henka_physics_joint_state* out_state);
size_t henka_physics_world_get_joint_count(const henka_physics_world* world);

typedef struct henka_physics_contact
{
    henka_physics_body_id body_a;
    henka_physics_body_id body_b;
    henka_vec3 normal;
    henka_vec3 point;
    float penetration;
    bool is_trigger;
} henka_physics_contact;

typedef struct henka_physics_event
{
    henka_physics_event_type type;
    henka_physics_contact contact;
} henka_physics_event;

typedef struct henka_physics_raycast_hit
{
    bool hit;
    henka_physics_body_id body;
    henka_vec3 point;
    henka_vec3 normal;
    float distance;
} henka_physics_raycast_hit;

typedef struct henka_physics_debug_shape
{
    henka_physics_body_id body;
    henka_transform transform;
    henka_physics_collider_desc collider;
    bool colliding;
    bool grounded;
} henka_physics_debug_shape;

henka_physics_material henka_physics_material_default(void);
henka_physics_collider_desc henka_physics_collider_sphere(float radius);
/* Creates an upright, world-Y capsule. half_height is the half-length of
 * the cylindrical center segment; zero is a sphere-equivalent capsule. */
henka_physics_collider_desc henka_physics_collider_capsule(
    float radius,
    float half_height);
henka_physics_collider_desc henka_physics_collider_box(henka_vec3 half_extents);
/* Explicit rotated box. Dimensions are local half extents, scaled by the
 * transform and rotated about the collider center. Existing BOX remains AABB. */
henka_physics_collider_desc henka_physics_collider_oriented_box(henka_vec3 half_extents);
/* Copies all parts into the descriptor. On failure, out is unchanged. */
henka_result henka_physics_collider_compound(const henka_physics_compound_part* parts,size_t count,
    henka_physics_collider_desc* out);
/* Pure geometry preflight, using the same normalized transform and collider
 * validity checks as body creation. Does not copy or retain any asset. */
henka_result henka_physics_collider_validate(henka_physics_collider_desc collider,henka_transform transform);
henka_physics_collider_desc henka_physics_collider_plane(henka_vec3 normal, float offset);
/*
 * The input height array is borrowed for this call only. A body created or
 * updated with this collider owns a checked copy for its lifetime. The
 * pointer returned by body state is read-only borrowed engine storage.
 */
henka_physics_collider_desc henka_physics_collider_heightfield(
    uint32_t samples_x,
    uint32_t samples_z,
    float cell_spacing,
    int32_t* heights_millimeters,
    henka_vec3 origin);
/*
 * Creates a bounded static triangle mesh collider. Input vertex and index
 * arrays are borrowed for this call only. A body created or updated with this
 * collider owns checked copies for its lifetime. The supported v1 narrowphase
 * pairs are dynamic/kinematic spheres, upright capsules, axis-aligned boxes,
 * and raycasts; mesh bodies are static.
 */
henka_physics_collider_desc henka_physics_collider_triangle_mesh(
    const henka_vec3* vertices,
    uint32_t vertex_count,
    const uint32_t* indices,
    uint32_t index_count);

henka_result henka_physics_world_create(henka_physics_world** out_world);
void henka_physics_world_destroy(henka_physics_world* world);
henka_result henka_physics_world_set_gravity(henka_physics_world* world, henka_vec3 gravity);
henka_vec3 henka_physics_world_get_gravity(const henka_physics_world* world);
henka_result henka_physics_world_set_fixed_timestep(henka_physics_world* world, float fixed_timestep);
float henka_physics_world_get_fixed_timestep(const henka_physics_world* world);
size_t henka_physics_world_get_body_count(const henka_physics_world* world);

henka_result henka_physics_body_create(henka_physics_world* world, const henka_physics_body_desc* desc, henka_physics_body_id* out_body);
/*
 * Removes only contacts and pair history involving body. Active destroyed-body
 * pairs append one EXIT event; unrelated queued events and pair history remain.
 */
henka_result henka_physics_body_destroy(henka_physics_world* world, henka_physics_body_id body);
henka_result henka_physics_body_get_state(const henka_physics_world* world, henka_physics_body_id body, henka_physics_body_state* out_state);
henka_result henka_physics_body_set_transform(henka_physics_world* world, henka_physics_body_id body, henka_transform transform, bool clear_velocity);
/* Reads the linked scene entity's current world transform into the body. This
 * does not write the scene or change the body's initial reset transform. A
 * live link is required; clear_velocity controls whether an explicit scene
 * move also clears the body's accumulated motion. */
henka_result henka_physics_body_sync_from_scene(henka_physics_world* world, henka_physics_body_id body, bool clear_velocity);
henka_result henka_physics_body_set_type(henka_physics_world* world, henka_physics_body_id body, henka_physics_body_type type);
henka_result henka_physics_body_set_collider(henka_physics_world* world, henka_physics_body_id body, henka_physics_collider_desc collider);

/* Editor-only checkpoint for an already linked, contact-free static box.
 * Validate against an isolated scene candidate before swapping its contents
 * into linked_scene. Apply revalidates the entire batch against the live
 * scene and commits without allocation or scene setters. Other bodies,
 * terrain links, contacts and joints are not disturbed. */
typedef struct henka_physics_editor_box_checkpoint
{
    henka_physics_body_id body;
    henka_entity entity;
    henka_transform transform;
    henka_bounds bounds;
} henka_physics_editor_box_checkpoint;
/* Editor proxy only. Preserve exact geometry bounds and user colliders. */
henka_vec3 henka_physics_editor_box_extents(henka_bounds bounds);
henka_result henka_physics_world_validate_editor_box_checkpoints(
    const henka_physics_world* world,const henka_scene* linked_scene,const henka_scene* prepared_scene,
    const henka_physics_editor_box_checkpoint* entries,size_t count);
henka_result henka_physics_world_apply_editor_box_checkpoints(
    henka_physics_world* world,henka_scene* linked_scene,
    const henka_physics_editor_box_checkpoint* entries,size_t count);

henka_result henka_physics_body_set_material(henka_physics_world* world, henka_physics_body_id body, henka_physics_material material);
henka_result henka_physics_body_set_linear_velocity(henka_physics_world* world, henka_physics_body_id body, henka_vec3 velocity);
henka_result henka_physics_body_set_angular_velocity(henka_physics_world* world, henka_physics_body_id body, henka_vec3 velocity);
henka_result henka_physics_body_apply_force(henka_physics_world* world, henka_physics_body_id body, henka_vec3 force);
henka_result henka_physics_body_apply_impulse(henka_physics_world* world, henka_physics_body_id body, henka_vec3 impulse);
/* Apply an instantaneous world-space impulse at an explicit world point.
 * Full rotational inertia is supported for dynamic spheres, oriented boxes
 * and compounds; legacy AABB/upright-capsule shapes reject this operation.
 * The lever arm is relative to the existing world-space collider center.
 * Both velocities publish atomically; poses, other bodies and accumulated
 * force/torque remain unchanged. Invalid inputs or numeric range failure
 * leave all body and world state unchanged. */
henka_result henka_physics_body_apply_impulse_at_point(
    henka_physics_world* world, henka_physics_body_id body,
    henka_vec3 impulse, henka_vec3 world_point);
henka_result henka_physics_body_apply_torque(henka_physics_world* world, henka_physics_body_id body, henka_vec3 torque);
henka_result henka_physics_body_clear_velocity(henka_physics_world* world, henka_physics_body_id body);

/*
 * Each fixed substep is atomic. Allocation failure returns
 * HENKA_ERROR_OUT_OF_MEMORY, finite input that cannot produce valid
 * representable simulation state returns HENKA_ERROR_NUMERIC_RANGE, and a
 * linked-scene transform publication that cannot advance the scene revision
 * returns HENKA_ERROR_LIMIT. Either failure leaves that substep's bodies,
 * contacts, pair history, events, accumulator, and linked scene transforms
 * unchanged. In a multi-substep update, earlier committed substeps remain
 * committed.
 */
henka_result henka_physics_world_step(henka_physics_world* world, float delta_seconds);
henka_result henka_physics_world_step_fixed(henka_physics_world* world);
/* Stage simultaneous kinematic velocities and the fixed step in one native
 * transaction. Entries must uniquely identify live kinematic bodies and
 * contain finite world-space velocities (angular in radians/second).
 * Unlisted bodies retain their existing commands. On any failure neither
 * requested velocities, bodies, contacts, events, warm history nor linked
 * scene transforms are published. A zero-count batch is the ordinary step. */
typedef struct henka_physics_kinematic_drive
{
    henka_physics_body_id body;
    henka_vec3 linear_velocity,angular_velocity;
} henka_physics_kinematic_drive;
henka_result henka_physics_world_step_fixed_kinematic_drives(henka_physics_world* world,
    const henka_physics_kinematic_drive* drives,size_t count);

/* Optional translational continuous collision detection for existing
 * sphere, upright capsule, AABB, static plane, static triangle mesh
 * and sampled heightfield pairs. Default false;
 * rotating geometry is not swept. A bounded impact budget rejects an
 * unconverged fixed step without publishing any candidate state. The
 * legacy base batch allowance scales linearly with live dynamic spheres;
 * consecutive nonadvancing batches retain the base stagnation guard.
 * Swept contacts are observed by the existing event history; the contact
 * array describes the final pose, including touching primitive pairs. */
/* Retained as a source-compatibility constant. CCD traversal storage grows
 * with world capacity; this value is not an enforced body-slot limit. */
#define HENKA_PHYSICS_CCD_MAX_BODY_SLOTS 256U
#define HENKA_PHYSICS_CCD_MAX_IMPACTS 32U
#define HENKA_PHYSICS_CCD_MAX_SURFACE_VISITS 262144U
#define HENKA_PHYSICS_CCD_MAX_TRIANGLE_VISITS HENKA_PHYSICS_CCD_MAX_SURFACE_VISITS
henka_result henka_physics_world_set_continuous_collision(henka_physics_world* world,bool enabled);
bool henka_physics_world_get_continuous_collision(const henka_physics_world* world);
/* Angular mode requires continuous collision. It advances actual poses
 * during CCD segments and uses conservative interval enclosures for
 * rotating OBBs/compounds. Near-contact uncertainty is bounded by the
 * spatial tolerance. Unresolved grazing/initial contacts and unsupported
 * rotating terrain contacts fail closed. Disabling CCD disables angular mode. */
#define HENKA_PHYSICS_ANGULAR_MAX_INTERVALS 4096U
#define HENKA_PHYSICS_ANGULAR_MAX_DEPTH 24U
#define HENKA_PHYSICS_ANGULAR_SKIN 0.0001
henka_result henka_physics_world_set_angular_collision(henka_physics_world* world,bool enabled);
bool henka_physics_world_get_angular_collision(const henka_physics_world* world);
typedef struct henka_physics_sweep_hit
{
    bool hit;
    henka_physics_body_id body;
    double fraction; /* [0,1] of requested displacement */
    henka_vec3 point,normal; /* contact point; normal points out of obstacle */
    float penetration; /* positive for initial penetration, zero at TOI */
} henka_physics_sweep_hit;
/* Query the existing body's collider at its current pose against one
 * specified frozen obstacle. Both reciprocal collision filters apply.
 * Touching solids that are not approached are not blocking; touching
 * triggers remain inclusive. Unsupported geometry returns INVALID_STATE,
 * never a fabricated clear result. Outputs remain unchanged on failure. */
henka_result henka_physics_body_sweep_against(const henka_physics_world* world,
    henka_physics_body_id body,henka_physics_body_id obstacle,henka_vec3 displacement,
    bool include_triggers,henka_physics_sweep_hit* out_hit);
/* Nearest supported blocking or trigger hit, with stable body-ID ties.
 * If any eligible pair is unsupported the query fails closed. */
henka_result henka_physics_world_sweep_body(const henka_physics_world* world,
    henka_physics_body_id body,henka_vec3 displacement,bool include_triggers,
    henka_physics_sweep_hit* out_hit);
/* Read-only simultaneous translation and axis-angle rotation vector
 * (radians, world axes) against a frozen obstacle. Angular casts report
 * inclusive initial contacts and conservative near-contact witnesses,
 * not an exact algebraic time of impact. No output changes on failure. */
henka_result henka_physics_body_sweep_motion_against(const henka_physics_world* world,
    henka_physics_body_id body,henka_physics_body_id obstacle,henka_vec3 displacement,
    henka_vec3 angular_displacement,bool include_triggers,henka_physics_sweep_hit* out_hit);
/* Try an exact rigid rotation around a fixed world-space point, with the
 * body center following the circular arc, not its endpoint chord. Supported
 * source: stationary, solid, kinematic oriented box with zero world-space
 * collider offset and no incident joint. Reciprocal filters and the existing
 * angular interval/surface budgets apply to every frozen solid obstacle.
 * A conservative hit returns SUCCESS with out_blocker.hit=true and no
 * mutation. A clear arc commits the linked scene/body transform together;
 * any error preserves both and out_blocker. Zero angular motion is a no-op.
 * Nonblocking triggers are not swept by this explicit pose operation. */
/* Read-only certification under the same restrictions. A clear result
 * leaves both pose and scene unchanged; failure leaves output unchanged. */
henka_result henka_physics_body_sweep_rotate_about_point(const henka_physics_world* world,
    henka_physics_body_id body,henka_vec3 world_pivot,henka_vec3 angular_displacement,
    henka_physics_sweep_hit* out_blocker);
henka_result henka_physics_body_try_rotate_about_point(henka_physics_world* world,
    henka_physics_body_id body,henka_vec3 world_pivot,henka_vec3 angular_displacement,
    henka_physics_sweep_hit* out_blocker);
henka_result henka_physics_world_reset(henka_physics_world* world);
/* Transactionally reset an explicit subset of unjointed dynamic bodies
 * to their original transforms and zero velocities/forces. Only their live
 * scene links and warm caches change. Last completed-step contact/event
 * observations remain until the next ordinary step. */
henka_result henka_physics_world_reset_selected(henka_physics_world* world,
    const henka_physics_body_id* bodies,size_t count);
/* Diagnostics describe the last committed fixed tick, not a failed
 * candidate. The advanced final solver uses bounded local rows. */
typedef struct henka_physics_contact_solver_stats
{
    size_t solid_pairs;
    size_t manifold_groups;
    size_t contact_rows;
    size_t warm_started_rows;
    unsigned iterations;
    size_t impact_batches;
    size_t impact_pairs;
    size_t impact_rows;
    size_t impact_warm_started_rows;
} henka_physics_contact_solver_stats;

henka_physics_contact_solver_stats henka_physics_world_get_contact_solver_stats(
    const henka_physics_world* world);

const henka_physics_contact* henka_physics_world_get_contacts(const henka_physics_world* world, size_t* out_count);
const henka_physics_event* henka_physics_world_get_events(const henka_physics_world* world, size_t* out_count);
/* Any finite nonzero ray direction is normalized; distance is in world units. */
henka_result henka_physics_world_raycast(const henka_physics_world* world, henka_ray ray, float max_distance, uint32_t layer_mask, henka_physics_raycast_hit* out_hit);
/* Debug geometry enumerates actual child shapes for compounds, repeating
 * the owning body ID. Other colliders still contribute one shape. */
size_t henka_physics_world_get_debug_shape_count(const henka_physics_world* world);
henka_result henka_physics_world_get_debug_shape(const henka_physics_world* world, size_t index, henka_physics_debug_shape* out_shape);

const char* henka_physics_body_type_get_label(henka_physics_body_type type);
const char* henka_physics_shape_type_get_label(henka_physics_shape_type type);
const char* henka_physics_event_type_get_label(henka_physics_event_type type);

#endif
