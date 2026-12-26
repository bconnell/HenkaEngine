#ifndef HENKA_PHYSICS2D_WORLD_H
#define HENKA_PHYSICS2D_WORLD_H

#include <henka/physics2d.h>
#include <henka/scene.h>

/* Bounded, caller-owned convex rigid-body world. Local polygon vertices
 * are strictly convex, CCW and contain the authored center of mass (0,0).
 * All lengths are world units. No implicit heap allocation or clock. */
#define HENKA_WORLD2D_MAX_BODIES 64U
#define HENKA_WORLD2D_MAX_VERTICES 8U
#define HENKA_WORLD2D_MAX_JOINTS 64U
#define HENKA_WORLD2D_MAX_CONTACTS ((HENKA_WORLD2D_MAX_BODIES*(HENKA_WORLD2D_MAX_BODIES-1U))/2U)
#define HENKA_WORLD2D_MAX_EVENTS (2U*HENKA_WORLD2D_MAX_CONTACTS)

typedef enum henka_world2d_shape_kind {
    HENKA_WORLD2D_CIRCLE=0, HENKA_WORLD2D_POLYGON
} henka_world2d_shape_kind;
typedef struct henka_world2d_shape {
    henka_world2d_shape_kind kind;
    float radius;
    uint32_t vertex_count;
    henka_vec2 vertices[HENKA_WORLD2D_MAX_VERTICES];
} henka_world2d_shape;
typedef struct henka_world2d_body {
    uint64_t id;
    henka_vec2 position, velocity;
    float angle, angular_velocity;
    henka_world2d_shape shape;
    float inverse_mass, inverse_inertia, restitution, friction, gravity_scale;
    uint32_t layer, mask, quiet_ticks;
    bool trigger, asleep;
    /* Accumulated world-space force and torque for the next successful tick. */
    henka_vec2 force;
    float torque;
    /* A zero-inverse-mass body may be explicitly driven by prescribed
     * linear/angular velocity. It exchanges contact impulses with dynamic
     * bodies without being displaced by them. Static/kinematic solid pairs
     * are observational contacts, not constraints; the motion owner must
     * sweep those trajectories.
     * Gravity, external loads and sleep never drive kinematic bodies. */
    bool kinematic;
    /* Static, axis-aligned rectangular platform with a +Y contact face.
     * Dynamic bodies approaching from above collide only with that face;
     * the sides and underside are passable. Kinematic controller paths
     * retain their separate swept one-way policy. Geometry queries remain
     * geometric, including all faces of this rectangle. */
    bool one_way;
} henka_world2d_body;
typedef enum henka_world2d_joint_kind {
    HENKA_WORLD2D_DISTANCE=0, HENKA_WORLD2D_REVOLUTE,
    HENKA_WORLD2D_WELD, HENKA_WORLD2D_PRISMATIC
} henka_world2d_joint_kind;
/* Distance: equal min/max fixes length. Revolute: coincident anchors,
 * optional relative angle limits and torque-limited motor. Weld: coincident
 * anchors and reference angle. Prismatic: normalized first-local axis,
 * signed translation range, fixed relative angle. All anchors body-local.
 * Angles/rates are radians and radians/s; max_motor_torque is nonnegative.
 * Inactive optional fields are ignored. Zero kind is distance. */
typedef struct henka_world2d_joint {
    uint64_t id, first_id, second_id;
    henka_vec2 first_anchor, second_anchor;
    float min_distance, max_distance;
    henka_world2d_joint_kind kind;
    henka_vec2 local_axis;
    float reference_angle, min_angle, max_angle;
    bool angle_limit;
    float motor_speed, max_motor_torque;
} henka_world2d_joint;
typedef struct henka_world2d_contact {
    uint64_t first_id, second_id;
    bool trigger;
} henka_world2d_contact;
typedef enum henka_world2d_event_kind {
    HENKA_WORLD2D_BEGIN=0, HENKA_WORLD2D_STAY, HENKA_WORLD2D_END
} henka_world2d_event_kind;
typedef struct henka_world2d_event {
    henka_world2d_contact contact;
    henka_world2d_event_kind kind;
} henka_world2d_event;
/* Contacts represent pairs observed at any time in the last successful
 * tick, including transient CCD hits. Events are ordered by pair ID;
 * changing trigger kind emits END then BEGIN for that pair. */
/* Optional low-speed contact impulse cache. A cache is derived solver
 * state, not an authored contact or an event. Do not modify individual
 * records directly. Use the toggle API to invalidate the cache. */
#define HENKA_WORLD2D_MAX_WARM_CONTACTS 256U
typedef struct henka_world2d_warm_contact {
    uint64_t first_id,second_id;
    henka_vec2 normal,first_local[2],second_local[2];
    float normal_impulse[2],tangent_impulse[2];
    float first_inverse_mass,second_inverse_mass,first_inverse_inertia,second_inverse_inertia;
    float first_friction,second_friction;
    uint32_t point_count;
} henka_world2d_warm_contact;
typedef struct henka_world2d {
    size_t body_count, joint_count, contact_count, event_count;
    uint64_t tick;
    henka_world2d_body bodies[HENKA_WORLD2D_MAX_BODIES];
    henka_world2d_joint joints[HENKA_WORLD2D_MAX_JOINTS];
    henka_world2d_contact contacts[HENKA_WORLD2D_MAX_CONTACTS];
    henka_world2d_event events[HENKA_WORLD2D_MAX_EVENTS];
    bool warm_enabled;
    size_t warm_count;
    float warm_dt;
    henka_world2d_warm_contact warm_contacts[HENKA_WORLD2D_MAX_WARM_CONTACTS];
} henka_world2d;
typedef struct henka_world2d_config {
    henka_vec2 gravity;
    float dt, bounce_threshold, sleep_linear, sleep_angular;
    uint32_t substeps, iterations, sleep_ticks;
} henka_world2d_config;
/* World and scratch must be distinct, nonoverlapping caller-owned objects.
 * Zero initialization creates an empty world. Body IDs are sorted unique;
 * joint endpoints must exist and event history must be canonical, as checked
 * by henka_world2d_validate. The committed world is unchanged on failure,
 * including contacts/events and tick. Scratch is unspecified on failure.
 * Fixed time, conservative bounded CCD and sequential contact constraints;
 * returns LIMIT on exhausted impact/rotation/constraint budgets. */
henka_result henka_world2d_step(henka_world2d* world,henka_world2d* scratch,
    const henka_world2d_config* config);
henka_result henka_world2d_box(henka_vec2 half,henka_world2d_shape* out);
/* Enable optional accumulated normal/friction impulses for persistent
 * low-speed, zero-restitution contacts during the first substep constraint
 * pass of each tick. High-speed, sleeping and unmatched pairs use the
 * ordinary solver. Extra contacts beyond the cache budget fall back.
 * Toggle clears the cache; disabled is the default. */
henka_result henka_world2d_set_warm_start(henka_world2d* world,bool enabled);
/* Uniform density (0 < density <= 100000) mass properties of a validated
 * local shape. Moments are about the authored origin and actual centroid.
 * Does not silently change the center of mass, body or inverse inertia.
 * Recenter geometry explicitly if using the physical uniform-density
 * centroid as the solver's body origin. Output is unchanged on failure. */
typedef struct henka_world2d_mass_properties {
    double area,mass,inertia_origin,inertia_centroid;
    henka_vec2 centroid;
} henka_world2d_mass_properties;
henka_result henka_world2d_shape_mass(const henka_world2d_shape* shape,double density,
    henka_world2d_mass_properties* out);
/* Conservative swept bounding-circle AABB candidates, including triggers.
 * Current linear velocities over [0,seconds], no acceleration prediction.
 * Stable ID order, reciprocal masks, no duplicate pairs. NULL/0 counts;
 * insufficient capacity reports count without writing pairs. */
henka_result henka_world2d_broadphase(const henka_world2d* world,float seconds,
    henka_physics2d_pair* pairs,size_t capacity,size_t* required_count);
henka_result henka_world2d_wake(henka_world2d* world,uint64_t id);
/* Change only the prescribed velocities of a valid kinematic body.
 * On failure all world state is preserved. The next successful tick
 * integrates the velocity; no teleport or implicit target is performed. */
henka_result henka_world2d_set_kinematic_velocity(henka_world2d* world,uint64_t id,
    henka_vec2 velocity,float angular_velocity);
/* The world pose is the latest committed snapshot. Offset is a world-space
 * vector relative to the center of mass, not an absolute point.
 * Accumulated loads survive failed ticks and clear only after success.
 * Impulses change velocity immediately; all load/impulse calls wake the
 * target only on a nonzero successful change. Immovable bodies reject
 * loads; zero inverse inertia suppresses angular response. */
henka_result henka_world2d_add_force(henka_world2d* world,uint64_t id,
    henka_vec2 force,henka_vec2 offset);
henka_result henka_world2d_add_torque(henka_world2d* world,uint64_t id,float torque);
henka_result henka_world2d_add_impulse(henka_world2d* world,uint64_t id,
    henka_vec2 impulse,henka_vec2 offset);
henka_result henka_world2d_add_angular_impulse(henka_world2d* world,uint64_t id,float impulse);
/* Geometry query independent of masks, mass and world membership. The
 * signed SAT separation is positive when separated and negative on overlap;
 * normal points from A to B. Points are supplied only within contact skin.
 * This is not an exact Euclidean distance query for disjoint polygons. */
typedef struct henka_world2d_manifold {
    henka_vec2 normal, points[2];
    float separation;
    uint32_t point_count;
} henka_world2d_manifold;
henka_result henka_world2d_measure_contact(const henka_world2d_body* first,
    const henka_world2d_body* second,henka_world2d_manifold* out);
/* Conservative relative linear/angular sweep over [0,seconds], maximum
 * 0.1 s. Uses current poses and velocities, ignoring mass, filters and
 * acceleration. A hit includes initial overlap/touch within contact skin.
 * A miss sets time=seconds and zero manifold. On cast-budget exhaustion or
 * invalid input the caller's output is unchanged. Not a Euclidean distance
 * or exact mathematical time-of-impact guarantee. */
typedef struct henka_world2d_cast_result {
    bool hit;
    double time;
    henka_world2d_manifold manifold;
} henka_world2d_cast_result;
henka_result henka_world2d_cast_pair(const henka_world2d_body* first,
    const henka_world2d_body* second,float seconds,henka_world2d_cast_result* out);
/* Read canonical root poses, simulate, then publish all transforms in one
 * scene transaction. Entity bindings are in body order and must be unique;
 * require unit planar scale and no 3D physics writer or transform locks.
 * The scene is borrowed for the call; world pose fields are snapshots, not
 * a second independently authoritative scene transform. */
henka_result henka_world2d_step_scene(henka_scene* scene,const henka_entity* entities,
    size_t count,henka_world2d* world,henka_world2d* scratch,
    const henka_world2d_config* config);

/* Exclusive scene writer link. Stores stable body/entity identity pairs
 * and retains the scene's lifetime token, not its destroyed entity storage.
 * The caller owns the world and scratch and must not copy the opaque link.
 * One active link per scene; 3D physics and unlinked 2D stepping are refused.
 * Scene-side pose changes remain authoritative and are read at each tick.
 * Detach before replacing body IDs or bindings. Destroying the scene
 * invalidates stepping but the link remains safe to destroy. */
typedef struct henka_world2d_scene_link henka_world2d_scene_link;
henka_result henka_world2d_scene_link_create(henka_scene* scene,
    const henka_entity* entities,size_t count,const henka_world2d* world,
    henka_world2d_scene_link** out_link);
void henka_world2d_scene_link_destroy(henka_world2d_scene_link* link);
/* Query active exclusive 2D ownership on a live borrowed scene. */
bool henka_world2d_scene_is_linked(const henka_scene* scene);
henka_result henka_world2d_scene_link_step(henka_world2d_scene_link* link,
    henka_world2d* world,henka_world2d* scratch,const henka_world2d_config* config);
/* Capture authoritative scene XY poses in an independent snapshot, preserving
 * simulation history and loads. External pose edits wake changed bodies and
 * invalidate cached impulses. No scene or input world mutation; snapshot
 * storage must be distinct. */
henka_result henka_world2d_scene_link_snapshot(const henka_world2d_scene_link* link,
    const henka_world2d* world,const henka_world2d_config* config,henka_world2d* snapshot);
/* Publish a previously validated decoded checkpoint to its original stable
 * body/entity binding set. Both dynamic and static XY poses are restored;
 * existing entity depth and all nonphysics presentation are preserved.
 * All four value objects must be disjoint. Failed scene preflight leaves
 * scene, world and config unchanged. Scene identities are not recreated. */
henka_result henka_world2d_scene_link_restore(henka_world2d_scene_link* link,
    henka_world2d* world,henka_world2d_config* config,
    const henka_world2d* candidate,const henka_world2d_config* candidate_config);

/* Validate the complete simulation/configuration and canonical event history
 * without stepping or mutating it. Prior contact/event IDs can be absent
 * from the currently edited body set. */
henka_result henka_world2d_validate(const henka_world2d* world,const henka_world2d_config* config);

/* H2PW v4 (reads v1-v3; missing kinematic/one-way flags default false): bounded little-endian IEEE binary32 checkpoint with CRC32.
 * Serializes active records and canonical zeroes for unused shape/joint
 * fields; no ABI padding, scene pointers or native entity handles.
 * CRC32 detects accidental corruption, not authenticity. All objects and
 * byte buffers must be nonoverlapping. NULL/0 measures exact capacity.
 * Encode leaves bytes unchanged on failure; decode leaves world/config
 * unchanged on failure (scratch may change). Caller rebinds scene IDs. */
#define HENKA_WORLD2D_CHECKPOINT_VERSION 4U
#define HENKA_WORLD2D_CHECKPOINT_MAX_BYTES (84U+156U*HENKA_WORLD2D_MAX_BODIES+84U*HENKA_WORLD2D_MAX_JOINTS+20U*HENKA_WORLD2D_MAX_CONTACTS+24U*HENKA_WORLD2D_MAX_EVENTS+100U*HENKA_WORLD2D_MAX_WARM_CONTACTS)
henka_result henka_world2d_checkpoint_encode(const henka_world2d* world,
    const henka_world2d_config* config,void* bytes,size_t capacity,size_t* required);
henka_result henka_world2d_checkpoint_decode(const void* bytes,size_t size,
    henka_world2d* world,henka_world2d* scratch,henka_world2d_config* config);

/* Explicit checkpoint file I/O beneath a trusted project/user-data root.
 * Relative paths use the existing confined path policy. Save uses an
 * exclusively created sibling .h2pw-tmp file and the engine's atomic
 * replacement primitive; a preexisting temp file is never removed.
 * Caller supplies bounded byte storage. No automatic save or load. */
henka_result henka_world2d_checkpoint_save_file(const henka_world2d* world,
    const henka_world2d_config* config,const char* root,const char* relative_path,
    void* bytes,size_t capacity);
henka_result henka_world2d_checkpoint_load_file(const char* root,const char* relative_path,
    void* bytes,size_t capacity,henka_world2d* world,henka_world2d* scratch,
    henka_world2d_config* config);

#endif
