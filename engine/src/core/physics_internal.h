#ifndef HENKA_PHYSICS_INTERNAL_H
#define HENKA_PHYSICS_INTERNAL_H

#include <stddef.h>

#include <henka/physics.h>

/* One-tick command; the physics candidate owns swept traversal. */
typedef struct henka_physics_traversal_request
{
    bool active;
    float step_height,snap_distance,slope_cosine;
    henka_vec3 drive;
    /* Inherited horizontal transport is independent of locomotor damping. */
    float carry_x, carry_z;
} henka_physics_traversal_request;
henka_result henka_physics_prepare_character_motion(henka_physics_world* world,
    henka_physics_body_id body,henka_vec3 velocity,henka_physics_traversal_request request);

/* Read-only internal state used by deterministic transaction tests. */
size_t henka_physics_test_get_current_pair_count(const henka_physics_world* world);
size_t henka_physics_test_get_previous_pair_count(const henka_physics_world* world);
float henka_physics_test_get_accumulator(const henka_physics_world* world);

#endif
