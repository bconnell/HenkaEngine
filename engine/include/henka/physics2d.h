#ifndef HENKA_PHYSICS2D_H
#define HENKA_PHYSICS2D_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <henka/math.h>
#include <henka/result.h>

#define HENKA_PHYSICS2D_MAX_OBSTACLES 4096U
/* Axis-aligned static boxes, unique nonzero IDs, one-way platforms face +Y.
 * Trigger boxes participate in overlap queries but never block movement. */
typedef struct henka_physics2d_box {
    henka_vec2 center, half;
    uint64_t id;
    uint32_t layer;
    bool trigger, one_way;
} henka_physics2d_box;
#define HENKA_PHYSICS2D_MAX_PATH_POINTS 4U
typedef struct henka_physics2d_motion {
    henka_vec2 position, remaining;
    bool blocked_x, blocked_y, grounded, ceiling;
    uint64_t ground_id;
    /* Actual traversed center polyline, start included. A stationary
     * move has one point. Unused points are zero on successful sweeps. */
    size_t path_count;
    henka_vec2 path[HENKA_PHYSICS2D_MAX_PATH_POINTS];
} henka_physics2d_motion;
/* Initial solid penetration is rejected. Touching is allowed. Swept box
 * motion slides against static geometry, with at most two axis stops.
 * Caller supplies immutable, nonaliasing obstacle data for the call. */
henka_result henka_physics2d_move_box(const henka_physics2d_box* boxes, size_t count,
    henka_vec2 position, henka_vec2 half, henka_vec2 displacement, uint32_t mask,
    bool drop_through, henka_physics2d_motion* out);
/* Same sweep/ground contract, stopping at the first hit instead of
 * sliding along a piecewise path. Useful when a convex kinematic proxy
 * must follow one straight segment for an entire fixed tick. */
henka_result henka_physics2d_move_box_linear(const henka_physics2d_box* boxes,size_t count,
    henka_vec2 position,henka_vec2 half,henka_vec2 displacement,uint32_t mask,
    bool drop_through,henka_physics2d_motion* out);

/* Resolve simultaneous straight-line controller motions with reciprocal
 * layer masks. Only intersecting paths are shortened; input order does not
 * affect the result (stable ID order). Initial penetration or bounded
 * convergence failure rejects the whole batch. Contacts at endpoints and
 * movement away from touching faces are allowed. Targets and flags are
 * published together only on success. */
#define HENKA_PHYSICS2D_MAX_LINEAR_MOTIONS 32U
typedef struct henka_physics2d_linear_motion {
    uint64_t id;
    uint32_t layer,mask;
    henka_vec2 start,half,target;
    bool blocked_x,blocked_y;
} henka_physics2d_linear_motion;
henka_result henka_physics2d_resolve_linear_motions(henka_physics2d_linear_motion* motions,size_t count);

/* Inclusive trigger crossings along a certified motion polyline. Each
 * selected trigger is returned once, in input order, even across multiple
 * segments. NULL/0 measures capacity; insufficient space writes no IDs.
 * The supplied path must contain 1-4 valid points and end at position. */
henka_result henka_physics2d_sweep_triggers(const henka_physics2d_box* boxes,size_t count,
    const henka_physics2d_motion* motion,henka_vec2 half,uint32_t mask,
    uint64_t* ids,size_t capacity,size_t* out_count);

/* Inclusive box/circle overlap against solid and trigger boxes. Results
 * are stable input order; NULL/0 counts only. No partial writes on limit. */
henka_result henka_physics2d_overlap_circle(const henka_physics2d_box* boxes, size_t count,
    henka_vec2 center, float radius, uint32_t mask, uint64_t* ids, size_t capacity, size_t* out_count);
henka_result henka_physics2d_overlap_box(const henka_physics2d_box* boxes, size_t count,
    henka_vec2 center, henka_vec2 half, uint32_t mask, uint64_t* ids, size_t capacity, size_t* out_count);

typedef enum henka_controller2d_mode { HENKA_CONTROLLER2D_PLATFORMER = 0, HENKA_CONTROLLER2D_TOP_DOWN } henka_controller2d_mode;
typedef struct henka_controller2d_config {
    henka_controller2d_mode mode;
    henka_vec2 half;
    float speed, acceleration, gravity, jump_speed, terminal_speed;
    uint32_t mask;
    /* Subsequent fixed ticks after leaving support or pressing jump;
     * zero disables the corresponding grace window. */
    uint32_t coyote_ticks, buffer_ticks;
} henka_controller2d_config;
/* Validate authored controller settings without advancing simulation. */
henka_result henka_controller2d_validate_config(const henka_controller2d_config* config);
typedef struct henka_controller2d_state {
    henka_vec2 velocity;
    uint32_t coyote_left, buffer_left;
    bool grounded, facing_left;
} henka_controller2d_state;
typedef struct henka_controller2d_input { henka_vec2 direction; bool jump_pressed, drop_through; } henka_controller2d_input;
/* One caller-owned fixed tick (0 < dt <= 0.1). Position is supplied by the
 * canonical transform owner, not stored in controller state. Input jump is
 * an edge, not a held button. All outputs are transactional on failure. */
henka_result henka_controller2d_step(const henka_controller2d_config* config,
    const henka_physics2d_box* boxes, size_t count, henka_controller2d_input input,
    float dt, henka_vec2* position, henka_controller2d_state* state, henka_physics2d_motion* out_motion);
/* Same input/state rules. The slid endpoint is certified with a straight
 * sweep; if its chord hits a blocker it stops at the first hit. This
 * preserves tangent movement on initial support contacts. */
henka_result henka_controller2d_step_linear(const henka_controller2d_config* config,
    const henka_physics2d_box* boxes,size_t count,henka_controller2d_input input,
    float dt,henka_vec2* position,henka_controller2d_state* state,henka_physics2d_motion* out_motion);


/* Translational axis-aligned rigid bodies. Sorted unique nonzero IDs give
 * deterministic pair order. inverse_mass=0 is immovable and requires zero
 * velocity. Both masks must accept the other layer. No rotation or hidden
 * clock. Callers own body storage and synchronize canonical transforms. */
#define HENKA_PHYSICS2D_MAX_BODIES 128U
#define HENKA_PHYSICS2D_MAX_SUBSTEPS 32U
#define HENKA_PHYSICS2D_MAX_SOLVER_ITERATIONS 32U
typedef struct henka_physics2d_body {
    henka_vec2 position, half, velocity;
    uint64_t id;
    uint32_t layer, mask;
    float inverse_mass, restitution, friction, gravity_scale;
} henka_physics2d_body;
typedef struct henka_physics2d_step_config {
    henka_vec2 gravity;
    float dt, bounce_threshold;
    uint32_t substeps, solver_iterations;
} henka_physics2d_step_config;
/* Bounded semi-implicit integration and sequential normal/friction impulses
 * with mass-weighted separation. Reject a substep if its predicted movement
 * exceeds half the smallest dynamic/solid half-extent, and reject unresolved
 * penetration > 0.001 units. This is not general continuous collision
 * detection. All outputs remain unchanged on failure. out may equal bodies;
 * otherwise input/output arrays must be disjoint. No allocation. */
henka_result henka_physics2d_step_bodies(const henka_physics2d_step_config* config,
    const henka_physics2d_body* bodies, size_t count,
    henka_physics2d_body* out, size_t capacity);


/* Broadphase candidate pairs in ascending (first_id, second_id) order.
 * Inclusive swept AABBs over [0,seconds] using current linear velocities,
 * without gravity or acceleration. Conservative candidates, not impacts.
 * Only reciprocal-mask pairs with at least one dynamic body are returned.
 * NULL/0 measures exact capacity; LIMIT never writes partial pairs. */
#define HENKA_PHYSICS2D_MAX_PAIRS ((HENKA_PHYSICS2D_MAX_BODIES * (HENKA_PHYSICS2D_MAX_BODIES-1U))/2U)
typedef struct henka_physics2d_pair {
    uint64_t first_id, second_id;
} henka_physics2d_pair;
henka_result henka_physics2d_broadphase(const henka_physics2d_body* bodies,size_t count,
    float seconds,henka_physics2d_pair* pairs,size_t capacity,size_t* required_count);

#endif
