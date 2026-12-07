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
typedef struct henka_physics2d_motion {
    henka_vec2 position, remaining;
    bool blocked_x, blocked_y, grounded, ceiling;
    uint64_t ground_id;
} henka_physics2d_motion;
/* Initial solid penetration is rejected. Touching is allowed. Swept box
 * motion slides against static geometry, with at most two axis stops.
 * Caller supplies immutable, nonaliasing obstacle data for the call. */
henka_result henka_physics2d_move_box(const henka_physics2d_box* boxes, size_t count,
    henka_vec2 position, henka_vec2 half, henka_vec2 displacement, uint32_t mask,
    bool drop_through, henka_physics2d_motion* out);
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
    uint32_t coyote_ticks, buffer_ticks;
} henka_controller2d_config;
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

#endif
