#include <math.h>
#include <stdio.h>
#include <string.h>

#include <henka/character_controller.h>
#include <henka/physics.h>
#include <henka/scene.h>

#include "test_suite.h"

static henka_character_controller_desc henka_test_character_controller_desc(void)
{
    henka_character_controller_desc desc = {0};
    desc.transform = henka_transform_identity();
    desc.transform.position = (henka_vec3){0.0f, 2.0f, 0.0f};
    desc.radius = 0.5f;
    desc.half_height = 0.75f;
    desc.max_speed = 3.0f;
    desc.jump_speed = 5.0f;
    desc.layer = 1U;
    desc.mask = HENKA_PHYSICS_ALL_LAYERS;
    return desc;
}

static void henka_test_character_controller_create_and_validate(void)
{
    henka_physics_world* world = NULL;
    henka_character_controller* controller = NULL;
    henka_character_controller_desc desc = henka_test_character_controller_desc();
    henka_character_controller_state state;
    henka_physics_body_state body_state;

    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_create(
        world, &desc, &controller) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(controller != NULL);
    HENKA_TEST_ASSERT(henka_character_controller_get_state(
        controller, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(state.body != HENKA_INVALID_PHYSICS_BODY_ID);
    HENKA_TEST_ASSERT(state.transform.position.y == 2.0f);
    HENKA_TEST_ASSERT(!state.grounded);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(
        world, state.body, &body_state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(body_state.collider.shape == HENKA_PHYSICS_SHAPE_CAPSULE);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        body_state.collider.data.capsule.half_height, 0.75f, 0.0001f);
    HENKA_TEST_ASSERT(henka_character_controller_set_planar_velocity(
        controller, (henka_vec3){1.0f, 0.0f, 2.0f}) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_set_planar_velocity(
        controller, (henka_vec3){1.0f, 0.1f, 2.0f}) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_character_controller_destroy(controller) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_get_body_count(world) == 0U);
    henka_physics_world_destroy(world);
}

static void henka_test_character_controller_moves_and_jumps(void)
{
    henka_physics_world* world = NULL;
    henka_character_controller* controller = NULL;
    henka_character_controller_desc desc = henka_test_character_controller_desc();
    henka_physics_body_desc floor_desc = {0};
    henka_character_controller_state state;
    henka_physics_body_state body_state;
    henka_physics_body_id floor;
    size_t step;

    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    floor_desc.type = HENKA_PHYSICS_BODY_STATIC;
    floor_desc.transform = henka_transform_identity();
    floor_desc.material = henka_physics_material_default();
    floor_desc.collider = henka_physics_collider_plane(
        (henka_vec3){0.0f, 1.0f, 0.0f}, 0.0f);
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &floor_desc, &floor) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_create(
        world, &desc, &controller) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_get_state(
        controller, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_set_planar_velocity(
        controller, (henka_vec3){100.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_prepare_step(controller) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(
        world, state.body, &body_state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(fabsf(body_state.linear_velocity.x - 3.0f) < 0.001f);
    for (step = 0U; step < 180U; ++step)
    {
        HENKA_TEST_ASSERT(henka_character_controller_prepare_step(controller) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_character_controller_sync_after_step(controller) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(henka_character_controller_get_state(controller, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(state.transform.position.x > 1.0f);
    HENKA_TEST_ASSERT(state.transform.position.y > 1.2f && state.transform.position.y < 1.3f);
    HENKA_TEST_ASSERT(state.grounded);
    HENKA_TEST_ASSERT(state.velocity.x > 0.0f && state.velocity.x <= 3.0f);
    HENKA_TEST_ASSERT(henka_character_controller_queue_jump(controller) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_prepare_step(controller) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_sync_after_step(controller) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_get_state(controller, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(state.velocity.y > 0.0f);
    HENKA_TEST_ASSERT(!state.grounded);
    HENKA_TEST_ASSERT(henka_character_controller_destroy(controller) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_destroy(world, floor) == HENKA_SUCCESS);
    henka_physics_world_destroy(world);
}

static void henka_test_character_controller_movement_tuning(void)
{
    henka_physics_world* world = NULL;
    henka_character_controller* controller = NULL;
    henka_character_controller_desc desc = henka_test_character_controller_desc();
    henka_character_controller_state state;

    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_create(
        world, &desc, &controller) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_set_movement_tuning(
        controller, 6.0f, 12.0f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_set_planar_velocity(
        controller, (henka_vec3){3.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_prepare_step(controller) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_get_state(controller, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.velocity.x, 0.1f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.velocity.z, 0.0f, 0.0001f);
    HENKA_TEST_ASSERT(henka_character_controller_prepare_step(controller) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_get_state(controller, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.velocity.x, 0.2f, 0.0001f);

    HENKA_TEST_ASSERT(henka_character_controller_set_planar_velocity(
        controller, (henka_vec3){0.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_prepare_step(controller) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_get_state(controller, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.velocity.x, 0.0f, 0.0001f);

    HENKA_TEST_ASSERT(henka_character_controller_set_movement_tuning(
        controller, NAN, 12.0f) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_character_controller_set_movement_tuning(
        controller, 6.0f, -1.0f) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_character_controller_destroy(controller) == HENKA_SUCCESS);
    henka_physics_world_destroy(world);
}

static void henka_test_character_controller_air_control(void)
{
    henka_physics_world* world = NULL;
    henka_character_controller* controller = NULL;
    henka_character_controller_desc desc = henka_test_character_controller_desc();
    henka_character_controller_state state;

    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(
        world, (henka_vec3){0.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_create(
        world, &desc, &controller) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_set_planar_velocity(
        controller, (henka_vec3){3.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_prepare_step(controller) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_get_state(controller, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.velocity.x, 3.0f, 0.0001f);
    HENKA_TEST_ASSERT(henka_character_controller_teleport(
        controller, desc.transform, true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_set_air_control(
        controller, 0.0f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_prepare_step(controller) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_get_state(controller, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.velocity.x, 0.0f, 0.0001f);

    HENKA_TEST_ASSERT(henka_character_controller_set_air_control(
        controller, 0.5f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_prepare_step(controller) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_get_state(controller, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.velocity.x, 1.5f, 0.0001f);

    HENKA_TEST_ASSERT(henka_character_controller_set_air_control(
        controller, 1.0f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_prepare_step(controller) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_get_state(controller, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.velocity.x, 3.0f, 0.0001f);

    HENKA_TEST_ASSERT(henka_character_controller_set_air_control(
        controller, NAN) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_character_controller_teleport(
        controller, desc.transform, true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_set_planar_velocity(
        controller, (henka_vec3){3.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_prepare_step(controller) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_get_state(controller, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.velocity.x, 3.0f, 0.0001f);
    HENKA_TEST_ASSERT(henka_character_controller_set_air_control(
        controller, 1.1f) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_character_controller_teleport(
        controller, desc.transform, true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_prepare_step(controller) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_get_state(controller, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.velocity.x, 3.0f, 0.0001f);
    HENKA_TEST_ASSERT(henka_character_controller_destroy(controller) == HENKA_SUCCESS);
    henka_physics_world_destroy(world);
}

static void henka_test_character_controller_teleport(void)
{
    henka_physics_world* world = NULL;
    henka_character_controller* controller = NULL;
    henka_character_controller_desc desc = henka_test_character_controller_desc();
    henka_character_controller_state state;
    henka_transform destination = henka_transform_identity();
    henka_transform invalid_destination;

    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_create(
        world, &desc, &controller) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_set_planar_velocity(
        controller, (henka_vec3){2.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_prepare_step(controller) == HENKA_SUCCESS);
    destination.position = (henka_vec3){5.0f, 4.0f, -2.0f};
    HENKA_TEST_ASSERT(henka_character_controller_teleport(
        controller, destination, true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_get_state(controller, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.transform.position.x, 5.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.transform.position.y, 4.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.transform.position.z, -2.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.velocity.x, 0.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.velocity.y, 0.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.velocity.z, 0.0f, 0.0001f);

    invalid_destination = destination;
    invalid_destination.scale.y = 0.0f;
    HENKA_TEST_ASSERT(henka_character_controller_teleport(
        controller, invalid_destination, true) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_character_controller_get_state(controller, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.transform.position.x, 5.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.transform.position.y, 4.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.transform.position.z, -2.0f, 0.0001f);
    HENKA_TEST_ASSERT(henka_character_controller_destroy(controller) == HENKA_SUCCESS);
    henka_physics_world_destroy(world);
}

static void henka_test_character_controller_slope_grounding(void)
{
    const float slope_angle = 20.0f * 3.14159265358979323846f / 180.0f;
    henka_physics_world* world = NULL;
    henka_character_controller* controller = NULL;
    henka_character_controller_desc desc = henka_test_character_controller_desc();
    henka_physics_body_desc floor_desc = {0};
    henka_character_controller_state state;
    henka_physics_body_id floor;
    size_t step;

    floor_desc.type = HENKA_PHYSICS_BODY_STATIC;
    floor_desc.transform = henka_transform_identity();
    floor_desc.material = henka_physics_material_default();
    floor_desc.collider = henka_physics_collider_plane(
        (henka_vec3){sinf(slope_angle), cosf(slope_angle), 0.0f}, 0.0f);

    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &floor_desc, &floor) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_create(
        world, &desc, &controller) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_set_slope_limit(
        controller, 30.0f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_set_slope_limit(
        controller, NAN) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_character_controller_set_slope_limit(
        controller, -1.0f) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_character_controller_set_slope_limit(
        controller, 91.0f) == HENKA_ERROR_INVALID_ARGUMENT);

    for (step = 0U; step < 180U; ++step)
    {
        HENKA_TEST_ASSERT(henka_character_controller_prepare_step(controller) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_character_controller_sync_after_step(controller) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(henka_character_controller_get_state(controller, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(state.grounded);
    HENKA_TEST_ASSERT(state.ground_normal.y > 0.9f);
    HENKA_TEST_ASSERT(state.ground_normal.x > 0.2f);
    HENKA_TEST_ASSERT(henka_character_controller_set_slope_limit(
        controller, 10.0f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_get_state(controller, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!state.grounded);
    HENKA_TEST_ASSERT(state.ground_normal.y == 0.0f);
    HENKA_TEST_ASSERT(henka_character_controller_set_slope_limit(
        controller, 30.0f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_get_state(controller, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(state.grounded);

    HENKA_TEST_ASSERT(henka_character_controller_destroy(controller) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_destroy(world, floor) == HENKA_SUCCESS);
    henka_physics_world_destroy(world);

    desc = henka_test_character_controller_desc();
    floor_desc.collider = henka_physics_collider_plane(
        (henka_vec3){sinf(50.0f * 3.14159265358979323846f / 180.0f),
            cosf(50.0f * 3.14159265358979323846f / 180.0f), 0.0f},
        0.0f);
    world = NULL;
    controller = NULL;
    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &floor_desc, &floor) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_create(
        world, &desc, &controller) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_set_slope_limit(
        controller, 30.0f) == HENKA_SUCCESS);
    for (step = 0U; step < 180U; ++step)
    {
        HENKA_TEST_ASSERT(henka_character_controller_prepare_step(controller) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_character_controller_sync_after_step(controller) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(henka_character_controller_get_state(controller, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!state.grounded);
    HENKA_TEST_ASSERT(state.ground_normal.y == 0.0f);
    HENKA_TEST_ASSERT(henka_character_controller_destroy(controller) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_destroy(world, floor) == HENKA_SUCCESS);
    henka_physics_world_destroy(world);
}

static void henka_test_character_controller_slides_along_wall(void)
{
    henka_physics_world* world = NULL;
    henka_character_controller* controller = NULL;
    henka_character_controller_desc controller_desc =
        henka_test_character_controller_desc();
    henka_physics_body_desc wall_desc = {0};
    henka_character_controller_state state;
    henka_physics_body_id wall;
    size_t step;

    controller_desc.transform.position = (henka_vec3){0.0f, 0.0f, 0.0f};
    wall_desc.type = HENKA_PHYSICS_BODY_STATIC;
    wall_desc.transform = henka_transform_identity();
    wall_desc.transform.position = (henka_vec3){2.0f, 0.0f, 0.0f};
    wall_desc.material = henka_physics_material_default();
    wall_desc.collider = henka_physics_collider_box(
        (henka_vec3){0.25f, 2.0f, 10.0f});

    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(
        world, (henka_vec3){0.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_create(
        world, &wall_desc, &wall) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_create(
        world, &controller_desc, &controller) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_set_planar_velocity(
        controller, (henka_vec3){3.0f, 0.0f, 3.0f}) == HENKA_SUCCESS);

    for (step = 0U; step < 180U; ++step)
    {
        HENKA_TEST_ASSERT(henka_character_controller_prepare_step(
            controller) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_character_controller_sync_after_step(
            controller) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(henka_character_controller_get_state(
        controller, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(state.transform.position.x < 1.4f);
    HENKA_TEST_ASSERT(state.transform.position.z > 2.0f);
    HENKA_TEST_ASSERT(state.velocity.x < 0.25f);
    HENKA_TEST_ASSERT(state.velocity.z > 1.8f);

    HENKA_TEST_ASSERT(henka_character_controller_destroy(controller) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_destroy(world, wall) == HENKA_SUCCESS);
    henka_physics_world_destroy(world);
}

static void henka_test_character_controller_traverses_walkable_slope(void)
{
    const float slope_angle = 20.0f * 3.14159265358979323846f / 180.0f;
    henka_physics_world* world = NULL;
    henka_character_controller* controller = NULL;
    henka_character_controller_desc desc = henka_test_character_controller_desc();
    henka_physics_body_desc floor_desc = {0};
    henka_character_controller_state state;
    henka_physics_body_id floor;
    henka_vec3 start_position;
    size_t step;

    desc.transform.position = (henka_vec3){-4.0f, 3.0f, 0.0f};
    floor_desc.type = HENKA_PHYSICS_BODY_STATIC;
    floor_desc.transform = henka_transform_identity();
    floor_desc.material = henka_physics_material_default();
    floor_desc.collider = henka_physics_collider_plane(
        (henka_vec3){sinf(slope_angle), cosf(slope_angle), 0.0f}, 0.0f);

    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_create(
        world, &floor_desc, &floor) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_create(
        world, &desc, &controller) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_set_slope_limit(
        controller, 30.0f) == HENKA_SUCCESS);
    for (step = 0U; step < 180U; ++step)
    {
        HENKA_TEST_ASSERT(henka_character_controller_prepare_step(
            controller) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_character_controller_sync_after_step(
            controller) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(henka_character_controller_get_state(
        controller, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(state.grounded);
    start_position = state.transform.position;

    HENKA_TEST_ASSERT(henka_character_controller_set_planar_velocity(
        controller, (henka_vec3){-1.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);
    for (step = 0U; step < 60U; ++step)
    {
        HENKA_TEST_ASSERT(henka_character_controller_prepare_step(
            controller) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_character_controller_sync_after_step(
            controller) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(henka_character_controller_get_state(
        controller, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(state.grounded);
    HENKA_TEST_ASSERT(state.transform.position.x < start_position.x - 0.5f);
    HENKA_TEST_ASSERT(state.transform.position.y > start_position.y + 0.1f);

    HENKA_TEST_ASSERT(henka_character_controller_destroy(controller) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_destroy(world, floor) == HENKA_SUCCESS);
    henka_physics_world_destroy(world);
}

static void henka_test_character_controller_follows_kinematic_platform(void)
{
    henka_physics_world* world = NULL;
    henka_character_controller* controller = NULL;
    henka_character_controller_desc controller_desc =
        henka_test_character_controller_desc();
    henka_physics_body_desc platform_desc = {0};
    henka_character_controller_state state;
    henka_physics_body_id platform;
    henka_vec3 start_position;
    size_t step;

    controller_desc.transform.position = (henka_vec3){0.0f, 2.5f, 0.0f};
    platform_desc.type = HENKA_PHYSICS_BODY_KINEMATIC;
    platform_desc.transform = henka_transform_identity();
    platform_desc.transform.position = (henka_vec3){0.0f, 0.25f, 0.0f};
    platform_desc.material = henka_physics_material_default();
    platform_desc.collider = henka_physics_collider_box(
        (henka_vec3){4.0f, 0.25f, 4.0f});

    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_create(
        world, &platform_desc, &platform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_create(
        world, &controller_desc, &controller) == HENKA_SUCCESS);

    for (step = 0U; step < 240U; ++step)
    {
        HENKA_TEST_ASSERT(henka_character_controller_prepare_step(
            controller) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_character_controller_sync_after_step(
            controller) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(henka_character_controller_get_state(
        controller, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(state.grounded);
    start_position = state.transform.position;

    HENKA_TEST_ASSERT(henka_physics_body_set_linear_velocity(
        world, platform, (henka_vec3){1.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);
    for (step = 0U; step < 60U; ++step)
    {
        HENKA_TEST_ASSERT(henka_character_controller_prepare_step(
            controller) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_character_controller_sync_after_step(
            controller) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(henka_character_controller_get_state(
        controller, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(state.grounded);
    HENKA_TEST_ASSERT(state.transform.position.x > start_position.x + 0.25f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        state.transform.position.y, start_position.y, 0.0001f);

    HENKA_TEST_ASSERT(henka_physics_body_destroy(world, platform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_prepare_step(
        controller) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_sync_after_step(
        controller) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_get_state(
        controller, &state) == HENKA_SUCCESS);
    henka_vec3 lost={1,1,1};
    HENKA_TEST_ASSERT(henka_character_controller_get_planar_carry(controller,&lost)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(lost.x==0 && lost.y==0 && lost.z==0);
    HENKA_TEST_ASSERT(!state.grounded);

    HENKA_TEST_ASSERT(henka_character_controller_destroy(controller) == HENKA_SUCCESS);
    henka_physics_world_destroy(world);
}

static void henka_test_character_controller_rotating_flat_platform(bool tuned)
{
    henka_physics_world* w=NULL;
    henka_physics_body_id platform;
    henka_character_controller* controller=NULL;
    henka_character_controller_state state;
    henka_physics_body_desc body={0};
    body.type=HENKA_PHYSICS_BODY_KINEMATIC;
    body.transform=henka_transform_identity();
    body.collider=henka_physics_collider_oriented_box((henka_vec3){4,0.5f,4});
    body.material=(henka_physics_material){0,0,0,0,0};
    HENKA_TEST_ASSERT(henka_physics_world_create(&w)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_continuous_collision(w,true)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_angular_collision(w,true)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(w,(henka_vec3){0,0,0})==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_fixed_timestep(w,0.025f)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&body,&platform)==HENKA_SUCCESS);
    henka_character_controller_desc desc=henka_test_character_controller_desc();
    desc.transform.position=(henka_vec3){2,1.75f,0};
    HENKA_TEST_ASSERT(henka_character_controller_create(w,&desc,&controller)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_get_state(controller,&state)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_set_material(w,state.body,(henka_physics_material){0,0,0,0,0})==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_prepare_step(controller)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_sync_after_step(controller)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_get_state(controller,&state)==HENKA_SUCCESS && state.grounded);
    HENKA_TEST_ASSERT(henka_physics_body_set_linear_velocity(w,platform,(henka_vec3){0.5f,0,0})==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_set_angular_velocity(w,platform,(henka_vec3){0,1.57079632679f,0})==HENKA_SUCCESS);
    if (tuned)
        HENKA_TEST_ASSERT(henka_character_controller_set_movement_tuning(controller,3,5)==HENKA_SUCCESS);
    henka_vec3 previous=state.transform.position,carry={0};
    HENKA_TEST_ASSERT(henka_character_controller_get_planar_carry(NULL,&carry)==HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_character_controller_get_planar_carry(controller,NULL)==HENKA_ERROR_INVALID_ARGUMENT);
    double slip=0,peak=0;
    for (size_t i=0;i<40;++i)
    {
        HENKA_TEST_ASSERT(henka_character_controller_prepare_step(controller)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_character_controller_sync_after_step(controller)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_character_controller_get_state(controller,&state)==HENKA_SUCCESS && state.grounded);
        HENKA_TEST_ASSERT(henka_character_controller_get_planar_carry(controller,&carry)==HENKA_SUCCESS);
        const double error=hypot((double)state.transform.position.x-previous.x-carry.x,
            (double)state.transform.position.z-previous.z-carry.z);
        slip+=error;
        peak=fmax(peak,error);
        previous=state.transform.position;
    }
    fprintf(stderr,"Rotating support tuning=%d total=%.9g peak=%.9g m\n",(int)tuned,slip,peak);
    HENKA_TEST_ASSERT(slip<1e-5 && peak<1e-6);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.transform.position.x,0.5f,0.002f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.transform.position.z,-2,0.002f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.transform.position.y,1.75f,0.001f);
    HENKA_TEST_ASSERT(henka_character_controller_destroy(controller)==HENKA_SUCCESS);
    henka_physics_world_destroy(w);
}

#define HENKA_TEST_ASSERT_GOTO_CLEANUP(condition) \
    do \
    { \
        if (!(condition)) \
        { \
            (void)fprintf(stderr, "assertion failed at %s:%d: %s\n", \
                __FILE__, __LINE__, #condition); \
            ++g_henka_test_failures; \
            goto cleanup; \
        } \
    } while (0)

static void henka_test_character_controller_vertical_platform_velocity(void)
{
    static const struct
    {
        float support_y;
        bool jumping;
        float expected_y;
    } cases[] = {
        {1.0f, false, 1.0f},
        {-1.0f, false, -1.0f},
        {1.0f, true, 6.0f},
        {-1.0f, true, 4.0f}
    };
    size_t index;

    for (index = 0U; index < sizeof(cases) / sizeof(cases[0]); ++index)
    {
        henka_physics_world* world = NULL;
        henka_character_controller* controller = NULL;
        henka_character_controller_desc controller_desc =
            henka_test_character_controller_desc();
        henka_physics_body_desc platform_desc = {0};
        henka_character_controller_state state;
        henka_physics_body_id platform = HENKA_INVALID_PHYSICS_BODY_ID;
        henka_vec3 support_velocity =
            {0.0f, cases[index].support_y, 0.0f};
        size_t step;

        controller_desc.transform.position = (henka_vec3){0.0f, 2.5f, 0.0f};
        platform_desc.type = HENKA_PHYSICS_BODY_KINEMATIC;
        platform_desc.transform = henka_transform_identity();
        platform_desc.transform.position = (henka_vec3){0.0f, 0.25f, 0.0f};
        platform_desc.material = henka_physics_material_default();
        platform_desc.collider = henka_physics_collider_box(
            (henka_vec3){4.0f, 0.25f, 4.0f});

        HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_physics_world_create(&world) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_physics_body_create(
            world, &platform_desc, &platform) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_character_controller_create(
            world, &controller_desc, &controller) == HENKA_SUCCESS);

        for (step = 0U; step < 240U; ++step)
        {
            HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_character_controller_prepare_step(
                controller) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_character_controller_sync_after_step(
                controller) == HENKA_SUCCESS);
        }
        HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_character_controller_get_state(
            controller, &state) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_GOTO_CLEANUP(state.grounded);

        /* Establish the real grounded boundary with a body whose world
         * velocity already includes its moving support's contribution. */
        HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_physics_body_set_linear_velocity(
            world, platform, support_velocity) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_physics_body_set_linear_velocity(
            world, state.body, support_velocity) == HENKA_SUCCESS);
        if (cases[index].jumping)
        {
            HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_character_controller_queue_jump(
                controller) == HENKA_SUCCESS);
        }
        HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_character_controller_prepare_step(
            controller) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_character_controller_get_state(
            controller, &state) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_GOTO_CLEANUP(
            fabsf(state.velocity.y - cases[index].expected_y) < 0.0001f);
        HENKA_TEST_ASSERT_GOTO_CLEANUP(!state.jump_queued);
        HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_character_controller_sync_after_step(
            controller) == HENKA_SUCCESS);

cleanup:
        if (controller != NULL)
        {
            const henka_result destroy_result = henka_character_controller_destroy(controller);
            if (destroy_result != HENKA_SUCCESS)
            {
                (void)fprintf(stderr,
                    "vertical-platform controller cleanup failed: %d\n",
                    (int)destroy_result);
                ++g_henka_test_failures;
            }
        }
        if (world != NULL)
        {
            if (platform != HENKA_INVALID_PHYSICS_BODY_ID)
            {
                const henka_result destroy_result = henka_physics_body_destroy(world, platform);
                if (destroy_result != HENKA_SUCCESS)
                {
                    (void)fprintf(stderr,
                    "vertical-platform body cleanup failed: %d\n",
                    (int)destroy_result);
                    ++g_henka_test_failures;
                }
            }
            henka_physics_world_destroy(world);
        }
    }
}

static void henka_test_character_controller_preserves_kinematic_slope_climb(void)
{
    henka_physics_world* world = NULL;
    henka_character_controller* controller = NULL;
    henka_character_controller_desc controller_desc =
        henka_test_character_controller_desc();
    henka_physics_body_desc support_desc = {0};
    henka_character_controller_state state;
    henka_physics_body_id support = HENKA_INVALID_PHYSICS_BODY_ID;
    henka_vec3 start_position;
    size_t step;

    controller_desc.transform.position = (henka_vec3){-13.0f, 22.0f, 0.0f};
    support_desc.type = HENKA_PHYSICS_BODY_KINEMATIC;
    support_desc.transform = henka_transform_identity();
    support_desc.material = henka_physics_material_default();
    support_desc.collider = henka_physics_collider_sphere(20.0f);

    HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_physics_body_create(
        world, &support_desc, &support) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_character_controller_create(
        world, &controller_desc, &controller) == HENKA_SUCCESS);

    for (step = 0U; step < 240U; ++step)
    {
        HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_character_controller_prepare_step(
            controller) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_character_controller_sync_after_step(
            controller) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_character_controller_get_state(
        controller, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_GOTO_CLEANUP(state.grounded);
    start_position = state.transform.position;

    HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_character_controller_set_planar_velocity(
        controller, (henka_vec3){1.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);
    for (step = 0U; step < 60U; ++step)
    {
        HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_character_controller_prepare_step(
            controller) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_character_controller_sync_after_step(
            controller) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_character_controller_get_state(
        controller, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_GOTO_CLEANUP(state.grounded);
    /* A stationary kinematic support contributes no vertical motion. The
     * controller must preserve the positive vertical component while climbing
     * its curved surface instead of replacing it with support Y. */
    HENKA_TEST_ASSERT_GOTO_CLEANUP(
        state.transform.position.x > start_position.x + 0.65f);

cleanup:
    if (controller != NULL)
    {
        const henka_result destroy_result = henka_character_controller_destroy(controller);
        if (destroy_result != HENKA_SUCCESS)
        {
            (void)fprintf(stderr,
                "kinematic-slope controller cleanup failed: %d\n",
                (int)destroy_result);
            ++g_henka_test_failures;
        }
    }
    if (world != NULL)
    {
        if (support != HENKA_INVALID_PHYSICS_BODY_ID)
        {
            const henka_result destroy_result = henka_physics_body_destroy(world, support);
            if (destroy_result != HENKA_SUCCESS)
            {
                (void)fprintf(stderr,
                    "kinematic-slope support cleanup failed: %d\n",
                    (int)destroy_result);
                ++g_henka_test_failures;
            }
        }
        henka_physics_world_destroy(world);
    }
}

static void henka_test_character_controller_follows_vertical_kinematic_platform(void)
{
    static const float support_velocities[] = {0.5f, -0.5f};
    size_t direction_index;

    for (direction_index = 0U;
         direction_index < sizeof(support_velocities) / sizeof(support_velocities[0]);
         ++direction_index)
    {
        henka_physics_world* world = NULL;
        henka_character_controller* controller = NULL;
        henka_character_controller_desc controller_desc =
            henka_test_character_controller_desc();
        henka_physics_body_desc platform_desc = {0};
        henka_character_controller_state controller_state;
        henka_physics_body_state platform_state;
        henka_physics_body_id platform = HENKA_INVALID_PHYSICS_BODY_ID;
        henka_vec3 controller_start;
        henka_vec3 platform_start;
        const float support_velocity = support_velocities[direction_index];
        size_t step;

        controller_desc.transform.position = (henka_vec3){0.0f, 2.5f, 0.0f};
        platform_desc.type = HENKA_PHYSICS_BODY_KINEMATIC;
        platform_desc.transform = henka_transform_identity();
        platform_desc.transform.position = (henka_vec3){0.0f, 0.25f, 0.0f};
        platform_desc.material = henka_physics_material_default();
        platform_desc.collider = henka_physics_collider_box(
            (henka_vec3){4.0f, 0.25f, 4.0f});

        HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_physics_world_create(&world) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_physics_body_create(
            world, &platform_desc, &platform) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_character_controller_create(
            world, &controller_desc, &controller) == HENKA_SUCCESS);

        for (step = 0U; step < 240U; ++step)
        {
            HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_character_controller_prepare_step(
                controller) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_character_controller_sync_after_step(
                controller) == HENKA_SUCCESS);
        }
        HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_character_controller_get_state(
            controller, &controller_state) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_GOTO_CLEANUP(controller_state.grounded);
        HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_physics_body_get_state(
            world, platform, &platform_state) == HENKA_SUCCESS);
        controller_start = controller_state.transform.position;
        platform_start = platform_state.transform.position;

        /* The controller already has this world velocity when it samples
         * its support. It must track the moving surface without repeatedly
         * accumulating the support contribution or losing contact. */
        HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_physics_body_set_linear_velocity(
            world, platform, (henka_vec3){0.0f, support_velocity, 0.0f}) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_physics_body_set_linear_velocity(
            world, controller_state.body,
            (henka_vec3){0.0f, support_velocity, 0.0f}) == HENKA_SUCCESS);
        for (step = 0U; step < 60U; ++step)
        {
            HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_character_controller_prepare_step(
                controller) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_character_controller_sync_after_step(
                controller) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_character_controller_get_state(
                controller, &controller_state) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT_GOTO_CLEANUP(controller_state.grounded);
        }
        HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_physics_body_get_state(
            world, platform, &platform_state) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_GOTO_CLEANUP(support_velocity *
            (platform_state.transform.position.y - platform_start.y) > 0.2f);
        HENKA_TEST_ASSERT_GOTO_CLEANUP(support_velocity *
            (controller_state.transform.position.y - controller_start.y) > 0.2f);
        HENKA_TEST_ASSERT_GOTO_CLEANUP(fabsf(
            (controller_state.transform.position.y - platform_state.transform.position.y) -
            (controller_start.y - platform_start.y)) < 0.05f);

        const float relative_y = fmaxf(0.0f, controller_state.velocity.y - support_velocity);
        /* Reverse only the platform. The rider must not launch away with
         * the previous frame's upward velocity when the lift descends. */
        HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_physics_body_set_linear_velocity(
            world, platform, (henka_vec3){0.0f, -support_velocity, 0.0f}) == HENKA_SUCCESS);
        for (step = 0U; step < 60U; ++step)
        {
            HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_character_controller_prepare_step(controller) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_character_controller_get_state(
                controller, &controller_state) == HENKA_SUCCESS);
            if (step == 0U)
            {
                HENKA_TEST_ASSERT_GOTO_CLEANUP(
                    fabsf(controller_state.velocity.y + support_velocity - relative_y) < 0.0001f);
            }
            HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_character_controller_sync_after_step(controller) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT_GOTO_CLEANUP(henka_character_controller_get_state(
                controller, &controller_state) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT_GOTO_CLEANUP(controller_state.grounded);
        }
        HENKA_TEST_ASSERT_GOTO_CLEANUP(fabsf(controller_state.transform.position.y - controller_start.y) < 0.05f);

cleanup:
        if (controller != NULL)
        {
            const henka_result destroy_result = henka_character_controller_destroy(controller);
            if (destroy_result != HENKA_SUCCESS)
            {
                (void)fprintf(stderr,
                    "vertical-platform controller cleanup failed: %d\n",
                    (int)destroy_result);
                ++g_henka_test_failures;
            }
        }
        if (world != NULL)
        {
            if (platform != HENKA_INVALID_PHYSICS_BODY_ID)
            {
                const henka_result destroy_result = henka_physics_body_destroy(world, platform);
                if (destroy_result != HENKA_SUCCESS)
                {
                    (void)fprintf(stderr,
                    "vertical-platform body cleanup failed: %d\n",
                    (int)destroy_result);
                    ++g_henka_test_failures;
                }
            }
            henka_physics_world_destroy(world);
        }
    }
}

#undef HENKA_TEST_ASSERT_GOTO_CLEANUP

static void henka_test_character_controller_syncs_linked_scene_entity(void)
{
    henka_scene* scene = NULL;
    henka_physics_world* world = NULL;
    henka_character_controller* controller = NULL;
    henka_character_controller_desc controller_desc =
        henka_test_character_controller_desc();
    henka_physics_body_desc floor_desc = {0};
    henka_character_controller_state state;
    henka_physics_body_id floor;
    henka_entity entity;
    henka_entity replacement;
    henka_transform scene_transform;
    henka_transform replacement_transform;
    henka_transform destination = henka_transform_identity();
    size_t step;

    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Character Controller");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    controller_desc.linked_scene = scene;
    controller_desc.linked_entity = entity;
    floor_desc.type = HENKA_PHYSICS_BODY_STATIC;
    floor_desc.transform = henka_transform_identity();
    floor_desc.material = henka_physics_material_default();
    floor_desc.collider = henka_physics_collider_plane(
        (henka_vec3){0.0f, 1.0f, 0.0f}, 0.0f);

    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_create(
        world, &floor_desc, &floor) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_create(
        world, &controller_desc, &controller) == HENKA_SUCCESS);

    for (step = 0U; step < 180U; ++step)
    {
        HENKA_TEST_ASSERT(henka_character_controller_prepare_step(
            controller) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_character_controller_sync_after_step(
            controller) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(henka_character_controller_get_state(
        controller, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_transform(
        scene, entity, &scene_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        scene_transform.position.x, state.transform.position.x, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        scene_transform.position.y, state.transform.position.y, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        scene_transform.position.z, state.transform.position.z, 0.0001f);

    destination.position = (henka_vec3){3.0f, 4.0f, -2.0f};
    HENKA_TEST_ASSERT(henka_character_controller_teleport(
        controller, destination, true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_transform(
        scene, entity, &scene_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        scene_transform.position.x, destination.position.x, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        scene_transform.position.y, destination.position.y, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        scene_transform.position.z, destination.position.z, 0.0001f);

    henka_scene_destroy_entity(scene, entity);
    replacement = henka_scene_create_entity_named(scene, "Replacement Character");
    HENKA_TEST_ASSERT(replacement != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(replacement != entity);
    replacement_transform = henka_transform_identity();
    replacement_transform.position = (henka_vec3){9.0f, 8.0f, 7.0f};
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(
        scene, replacement, replacement_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_prepare_step(
        controller) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_sync_after_step(
        controller) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_transform(
        scene, replacement, &scene_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        scene_transform.position.x, replacement_transform.position.x, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        scene_transform.position.y, replacement_transform.position.y, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        scene_transform.position.z, replacement_transform.position.z, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        scene_transform.rotation.x, replacement_transform.rotation.x, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        scene_transform.rotation.y, replacement_transform.rotation.y, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        scene_transform.rotation.z, replacement_transform.rotation.z, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        scene_transform.rotation.w, replacement_transform.rotation.w, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        scene_transform.scale.x, replacement_transform.scale.x, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        scene_transform.scale.y, replacement_transform.scale.y, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        scene_transform.scale.z, replacement_transform.scale.z, 0.0001f);

    HENKA_TEST_ASSERT(henka_character_controller_destroy(controller) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_destroy(world, floor) == HENKA_SUCCESS);
    henka_physics_world_destroy(world);
    henka_scene_destroy(scene);
}

static void henka_test_character_controller_syncs_linked_hierarchy_entity(void)
{
    henka_scene* scene = NULL;
    henka_physics_world* world = NULL;
    henka_character_controller* controller = NULL;
    henka_character_controller_desc desc = henka_test_character_controller_desc();
    henka_entity parent = HENKA_INVALID_ENTITY;
    henka_entity child = HENKA_INVALID_ENTITY;
    henka_character_controller_state state;
    henka_transform parent_transform = henka_transform_identity();
    henka_transform child_transform = henka_transform_identity();
    henka_transform world_transform;
    henka_transform local_transform;

    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(
        world,
        (henka_vec3){0.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);

    parent = henka_scene_create_entity_named(scene, "Character hierarchy parent");
    child = henka_scene_create_entity_named(scene, "Character hierarchy child");
    HENKA_TEST_ASSERT(parent != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(child != HENKA_INVALID_ENTITY);

    parent_transform.position = (henka_vec3){10.0f, 0.0f, 0.0f};
    child_transform.position = (henka_vec3){2.0f, 2.0f, 0.0f};
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(
        scene,
        parent,
        parent_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(
        scene,
        child,
        child_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_parent(
        scene,
        child,
        parent,
        HENKA_SCENE_PARENT_KEEP_LOCAL) == HENKA_SUCCESS);

    desc.transform.position = (henka_vec3){12.0f, 2.0f, 0.0f};
    desc.linked_scene = scene;
    desc.linked_entity = child;
    HENKA_TEST_ASSERT(henka_character_controller_create(
        world,
        &desc,
        &controller) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_world_transform(
        scene,
        child,
        &world_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_local_transform(
        scene,
        child,
        &local_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(world_transform.position.x, 12.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(local_transform.position.x, 2.0f, 0.0001f);

    parent_transform.position.x = 20.0f;
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(
        scene,
        parent,
        parent_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_world_transform(
        scene,
        child,
        &world_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(world_transform.position.x, 22.0f, 0.0001f);
    HENKA_TEST_ASSERT(henka_character_controller_prepare_step(controller) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_sync_after_step(controller) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_get_state(
        controller,
        &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.transform.position.x, 22.0f, 0.0001f);
    HENKA_TEST_ASSERT(henka_scene_get_entity_local_transform(
        scene,
        child,
        &local_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(local_transform.position.x, 2.0f, 0.0001f);

    parent_transform.position.x = 10.0f;
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(
        scene,
        parent,
        parent_transform) == HENKA_SUCCESS);

    world_transform = desc.transform;
    world_transform.position.x = 14.0f;
    HENKA_TEST_ASSERT(henka_character_controller_teleport(
        controller,
        world_transform,
        true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_world_transform(
        scene,
        child,
        &world_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_local_transform(
        scene,
        child,
        &local_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(world_transform.position.x, 14.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(local_transform.position.x, 4.0f, 0.0001f);

    HENKA_TEST_ASSERT(henka_character_controller_prepare_step(controller) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_sync_after_step(controller) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_get_state(
        controller,
        &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_world_transform(
        scene,
        child,
        &world_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_local_transform(
        scene,
        child,
        &local_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        state.transform.position.x,
        world_transform.position.x,
        0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(world_transform.position.x, 14.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(local_transform.position.x, 4.0f, 0.0001f);

    HENKA_TEST_ASSERT(henka_character_controller_destroy(controller) == HENKA_SUCCESS);
    henka_physics_world_destroy(world);
    henka_scene_destroy(scene);
}

static void henka_test_character_controller_failure_boundaries(void)
{
    henka_physics_world* world = NULL;
    henka_character_controller* controller = NULL;
    henka_character_controller_desc desc = henka_test_character_controller_desc();
    henka_character_controller_state state;
    henka_character_controller_state before;

    HENKA_TEST_ASSERT(henka_character_controller_create(
        NULL, &desc, &controller) == HENKA_ERROR_INVALID_ARGUMENT);
    desc.radius = 0.0f;
    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_create(
        world, &desc, &controller) == HENKA_ERROR_INVALID_ARGUMENT);
    desc = henka_test_character_controller_desc();
    desc.mask = 0U;
    HENKA_TEST_ASSERT(henka_character_controller_create(
        world, &desc, &controller) == HENKA_ERROR_INVALID_ARGUMENT);
    desc = henka_test_character_controller_desc();
    HENKA_TEST_ASSERT(henka_character_controller_create(
        world, &desc, &controller) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_get_state(controller, &before) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_destroy(world, before.body) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_prepare_step(controller) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_character_controller_set_slope_limit(
        controller, 30.0f) == HENKA_ERROR_INVALID_ARGUMENT);
    memset(&state, 0xA5, sizeof(state));
    HENKA_TEST_ASSERT(henka_character_controller_get_state(controller, &state) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(state.body == HENKA_INVALID_PHYSICS_BODY_ID);
    HENKA_TEST_ASSERT(henka_character_controller_set_movement_tuning(
        controller, 6.0f, 12.0f) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_character_controller_teleport(
        controller, henka_transform_identity(), true) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_character_controller_set_planar_velocity(
        controller, (henka_vec3){1.0f, 0.0f, 0.0f}) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_character_controller_queue_jump(controller) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_character_controller_destroy(controller) == HENKA_SUCCESS);
    henka_physics_world_destroy(world);
}

static void henka_test_character_controller_continuous_wall(void)
{
    /* Exercise the real owned capsule and linked-scene publication. */
    for (unsigned mesh=0;mesh<2U;++mesh)
    {
        henka_scene* scene=NULL;
        henka_physics_world* world=NULL;
        henka_character_controller* controller=NULL;
        henka_character_controller_desc desc=henka_test_character_controller_desc();
        henka_character_controller_state state;
        henka_transform linked;
        henka_physics_body_id wall;
        const henka_vec3 vertices[]={{0,-3,-10},{0,3,-10},{0,3,10},{0,-3,10}};
        const uint32_t indices[]={0,1,2,0,2,3};
        HENKA_TEST_ASSERT(henka_scene_create(&scene)==HENKA_SUCCESS);
        const henka_entity entity=henka_scene_create_entity_named(scene,"Swept character");
        HENKA_TEST_ASSERT(entity!=HENKA_INVALID_ENTITY);
        HENKA_TEST_ASSERT(henka_physics_world_create(&world)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_set_continuous_collision(world,true)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_set_gravity(world,(henka_vec3){0,0,0})==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_set_fixed_timestep(world,0.1f)==HENKA_SUCCESS);
        henka_physics_body_desc obstacle={0};
        obstacle.type=HENKA_PHYSICS_BODY_STATIC;
        obstacle.transform=henka_transform_identity();
        obstacle.collider=mesh?henka_physics_collider_triangle_mesh(vertices,4,indices,6):
            henka_physics_collider_box((henka_vec3){0.01f,3,10});
        HENKA_TEST_ASSERT(henka_physics_body_create(world,&obstacle,&wall)==HENKA_SUCCESS);
        desc.transform.position=(henka_vec3){-5,0,0};
        desc.linked_scene=scene;desc.linked_entity=entity;
        desc.radius=0.25f;desc.half_height=0.5f;desc.max_speed=120;
        HENKA_TEST_ASSERT(henka_character_controller_create(world,&desc,&controller)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_character_controller_get_state(controller,&state)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_body_set_material(world,state.body,(henka_physics_material){0,0,0,0,0})==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_character_controller_set_planar_velocity(controller,(henka_vec3){100,0,20})==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_character_controller_prepare_step(controller)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_character_controller_sync_after_step(controller)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_character_controller_get_state(controller,&state)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(state.transform.position.x,mesh?-0.25f:-0.26f,0.0002f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(state.transform.position.z,2,0.0002f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(state.velocity.x,0,0.0002f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(state.velocity.z,20,0.0002f);
        HENKA_TEST_ASSERT(henka_scene_get_entity_transform(scene,entity,&linked)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(linked.position.x,state.transform.position.x,0.000001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(linked.position.z,state.transform.position.z,0.000001f);
        HENKA_TEST_ASSERT(henka_character_controller_destroy(controller)==HENKA_SUCCESS);
        henka_physics_world_destroy(world);henka_scene_destroy(scene);
    }
}

static size_t traversal_trigger_count(const henka_physics_world* w,henka_physics_body_id a,henka_physics_body_id b)
{
    size_t count=0,result=0;
    const henka_physics_event* events=henka_physics_world_get_events(w,&count);
    for (size_t i=0;i<count;++i)
    {
        const henka_physics_contact c=events[i].contact;
        if (events[i].type==HENKA_PHYSICS_EVENT_TRIGGER_ENTER &&
            ((c.body_a==a && c.body_b==b) || (c.body_a==b && c.body_b==a))) ++result;
    }
    return result;
}

static void henka_test_character_controller_swept_step(void)
{
    /* Static curb, ceiling, tall curb, moving curb and moving ceiling. */
    for (unsigned variant=0;variant<5U;++variant)
    {
        henka_physics_world* w=NULL;
        henka_scene* scene=NULL;
        henka_character_controller* controller=NULL;
        henka_physics_body_id floor,curb,trigger,ceiling;
        henka_character_controller_state state;
        HENKA_TEST_ASSERT(henka_scene_create(&scene)==HENKA_SUCCESS);
        const henka_entity entity=henka_scene_create_entity_named(scene,"Traversal test");
        HENKA_TEST_ASSERT(entity!=HENKA_INVALID_ENTITY);
        HENKA_TEST_ASSERT(henka_physics_world_create(&w)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_set_continuous_collision(w,true)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_set_fixed_timestep(w,0.1f)==HENKA_SUCCESS);
        henka_physics_body_desc b={0};
        b.type=HENKA_PHYSICS_BODY_STATIC;b.transform=henka_transform_identity();
        b.collider=henka_physics_collider_plane((henka_vec3){0,1,0},0);
        HENKA_TEST_ASSERT(henka_physics_body_create(w,&b,&floor)==HENKA_SUCCESS);
        const float height=variant==2U?0.7f:0.4f;
        b.collider=henka_physics_collider_box((henka_vec3){1,height*0.5f,2});
        b.transform.position=(henka_vec3){1,height*0.5f,0};
        if (variant==3U) {b.type=HENKA_PHYSICS_BODY_KINEMATIC;b.linear_velocity.x=1;}
        HENKA_TEST_ASSERT(henka_physics_body_create(w,&b,&curb)==HENKA_SUCCESS);
        b.collider=henka_physics_collider_sphere(0.03f);b.collider.is_trigger=true;
        b.transform.position=(henka_vec3){0,1.97f,0};
        HENKA_TEST_ASSERT(henka_physics_body_create(w,&b,&trigger)==HENKA_SUCCESS);
        if (variant==1U || variant==4U)
        {
            if (variant==4U) {b.type=HENKA_PHYSICS_BODY_KINEMATIC;b.linear_velocity.x=-1;}
            b.collider=henka_physics_collider_box((henka_vec3){2,0.1f,2});
            b.transform.position=(henka_vec3){0,1.8f,0};
            HENKA_TEST_ASSERT(henka_physics_body_create(w,&b,&ceiling)==HENKA_SUCCESS);
        }
        henka_character_controller_desc desc=henka_test_character_controller_desc();
        desc.transform.position=(henka_vec3){-0.5f,0.75f,0};
        desc.radius=0.25f;desc.half_height=0.5f;desc.max_speed=10;
        desc.linked_scene=scene;desc.linked_entity=entity;
        HENKA_TEST_ASSERT(henka_character_controller_create(w,&desc,&controller)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_character_controller_get_state(controller,&state)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_body_set_material(w,state.body,(henka_physics_material){0,0,0,0,0})==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_character_controller_set_traversal(controller,0.5f,0.5f,true)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_character_controller_set_traversal(controller,2,0,true)==HENKA_ERROR_INVALID_ARGUMENT);
        HENKA_TEST_ASSERT(henka_character_controller_prepare_step(controller)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_character_controller_sync_after_step(controller)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_character_controller_get_state(controller,&state)==HENKA_SUCCESS && state.grounded);
        HENKA_TEST_ASSERT(henka_character_controller_set_planar_velocity(controller,(henka_vec3){10,0,0})==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_character_controller_prepare_step(controller)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_character_controller_sync_after_step(controller)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_character_controller_get_state(controller,&state)==HENKA_SUCCESS);
        if (variant==0U || variant==3U)
        {
            HENKA_TEST_ASSERT_FLOAT_CLOSE(state.transform.position.x,0.5f,0.0002f);
            HENKA_TEST_ASSERT_FLOAT_CLOSE(state.transform.position.y,1.15f,0.0002f);
            HENKA_TEST_ASSERT(state.grounded);
            HENKA_TEST_ASSERT(traversal_trigger_count(w,state.body,trigger)==1);
            for (size_t step=0;step<2U;++step)
            {
                HENKA_TEST_ASSERT(henka_character_controller_prepare_step(controller)==HENKA_SUCCESS);
                HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
                HENKA_TEST_ASSERT(henka_character_controller_sync_after_step(controller)==HENKA_SUCCESS);
            }
            HENKA_TEST_ASSERT(henka_character_controller_get_state(controller,&state)==HENKA_SUCCESS);
            HENKA_TEST_ASSERT_FLOAT_CLOSE(state.transform.position.x,variant==3U?2.7f:2.5f,0.0003f);
            HENKA_TEST_ASSERT_FLOAT_CLOSE(state.transform.position.y,0.75f,0.0002f);
            HENKA_TEST_ASSERT(state.grounded);
            HENKA_TEST_ASSERT(henka_character_controller_set_planar_velocity(controller,(henka_vec3){0,0,0})==HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_character_controller_queue_jump(controller)==HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_character_controller_prepare_step(controller)==HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_character_controller_sync_after_step(controller)==HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_character_controller_get_state(controller,&state)==HENKA_SUCCESS);
            HENKA_TEST_ASSERT(!state.grounded && state.transform.position.y>1);
        }
        else
        {
            HENKA_TEST_ASSERT(state.transform.position.x<=-0.24f);
            HENKA_TEST_ASSERT_FLOAT_CLOSE(state.transform.position.y,0.75f,0.002f);
            HENKA_TEST_ASSERT(traversal_trigger_count(w,state.body,trigger)==0);
        }
        henka_transform linked;
        HENKA_TEST_ASSERT(henka_scene_get_entity_transform(scene,entity,&linked)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(linked.position.x,state.transform.position.x,0.000001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(linked.position.y,state.transform.position.y,0.000001f);
        HENKA_TEST_ASSERT(henka_character_controller_destroy(controller)==HENKA_SUCCESS);
        henka_physics_world_destroy(w);henka_scene_destroy(scene);
    }
}

/* Walk from a static ledge onto a descending kinematic support. The
 * final support pose, not a fictitious extra second of platform motion,
 * determines the snap distance and inherited vertical velocity. */
static void henka_test_character_controller_moving_snap(void)
{
    henka_physics_world* w=NULL;
    henka_character_controller* controller=NULL;
    henka_physics_body_id ledge,platform;
    henka_character_controller_state state;
    HENKA_TEST_ASSERT(henka_physics_world_create(&w)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_continuous_collision(w,true)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_fixed_timestep(w,0.1f)==HENKA_SUCCESS);
    henka_physics_body_desc b={0};
    b.type=HENKA_PHYSICS_BODY_STATIC;
    b.transform=henka_transform_identity();
    b.transform.position=(henka_vec3){-1,0.2f,0};
    b.collider=henka_physics_collider_box((henka_vec3){1,0.2f,2});
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&b,&ledge)==HENKA_SUCCESS);
    b.type=HENKA_PHYSICS_BODY_KINEMATIC;
    b.transform.position=(henka_vec3){1.5f,-0.25f,0};
    b.collider=henka_physics_collider_box((henka_vec3){1.5f,0.25f,2});
    b.linear_velocity.y=-0.5f;
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&b,&platform)==HENKA_SUCCESS);
    henka_character_controller_desc desc=henka_test_character_controller_desc();
    desc.transform.position=(henka_vec3){-0.5f,1.15f,0};
    desc.radius=0.25f;desc.half_height=0.5f;desc.max_speed=10;
    HENKA_TEST_ASSERT(henka_character_controller_create(w,&desc,&controller)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_get_state(controller,&state)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_set_material(w,state.body,(henka_physics_material){0,0,0,0,0})==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_set_traversal(controller,0,0.7f,false)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_prepare_step(controller)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_sync_after_step(controller)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_get_state(controller,&state)==HENKA_SUCCESS && state.grounded);
    HENKA_TEST_ASSERT(henka_character_controller_set_planar_velocity(controller,(henka_vec3){10,0,0})==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_prepare_step(controller)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_sync_after_step(controller)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_get_state(controller,&state)==HENKA_SUCCESS && state.grounded);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.transform.position.x,0.5f,0.0003f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.transform.position.y,0.65f,0.0003f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.velocity.y,-0.5f,0.0003f);
    HENKA_TEST_ASSERT(henka_character_controller_set_planar_velocity(controller,(henka_vec3){0,0,0})==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_queue_jump(controller)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_prepare_step(controller)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_sync_after_step(controller)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_get_state(controller,&state)==HENKA_SUCCESS && !state.grounded);
    HENKA_TEST_ASSERT(state.transform.position.y>0.65f);
    HENKA_TEST_ASSERT(henka_character_controller_destroy(controller)==HENKA_SUCCESS);
    henka_physics_world_destroy(w);
}

static void henka_test_character_controller_tangent_speed(void)
{
    henka_physics_world* w=NULL;
    henka_character_controller* controller=NULL;
    henka_physics_body_id plane;
    henka_character_controller_state state;
    const float cosine=0.8660254037844386f;
    HENKA_TEST_ASSERT(henka_physics_world_create(&w)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_continuous_collision(w,true)==HENKA_SUCCESS);
    henka_physics_body_desc b={0};
    b.type=HENKA_PHYSICS_BODY_STATIC;b.transform=henka_transform_identity();
    b.collider=henka_physics_collider_plane((henka_vec3){-0.5f,cosine,0},0);
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&b,&plane)==HENKA_SUCCESS);
    henka_character_controller_desc desc=henka_test_character_controller_desc();
    desc.radius=0.25f;desc.half_height=0.5f;desc.max_speed=3;
    desc.transform.position=(henka_vec3){0,0.5f+0.25f/cosine,0};
    HENKA_TEST_ASSERT(henka_character_controller_create(w,&desc,&controller)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_get_state(controller,&state)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_set_material(w,state.body,(henka_physics_material){0,0,0,0,0})==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_set_traversal(controller,0,0,true)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_prepare_step(controller)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_sync_after_step(controller)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_get_state(controller,&state)==HENKA_SUCCESS && state.grounded);
    HENKA_TEST_ASSERT(henka_character_controller_set_planar_velocity(controller,(henka_vec3){3,0,0})==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_prepare_step(controller)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_get_state(controller,&state)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.velocity.x,3*cosine,0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.velocity.y,1.5f,0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_vec3_length(state.velocity),3,0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_vec3_dot(state.velocity,state.ground_normal),0,0.0001f);
    HENKA_TEST_ASSERT(henka_character_controller_destroy(controller)==HENKA_SUCCESS);
    henka_physics_world_destroy(w);
}

static void henka_test_character_controller_keeps_grounding_after_traversal_walk(void)
{
    henka_physics_world* world = NULL;
    henka_character_controller* controller = NULL;
    henka_physics_body_desc floor = {0};
    henka_character_controller_desc desc = henka_test_character_controller_desc();
    henka_character_controller_state state;

    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_continuous_collision(world, true) == HENKA_SUCCESS);
    floor.type = HENKA_PHYSICS_BODY_STATIC;
    floor.transform = henka_transform_identity();
    floor.transform.position = (henka_vec3){0.0f, -0.5f, 0.0f};
    floor.collider = henka_physics_collider_box((henka_vec3){20.0f, 0.5f, 20.0f});
    henka_physics_body_id floor_id = HENKA_INVALID_PHYSICS_BODY_ID;
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &floor, &floor_id) == HENKA_SUCCESS);

    desc.transform.position = (henka_vec3){0.0f, 2.0f, 0.0f};
    desc.radius = 0.45f;
    desc.half_height = 0.5f;
    desc.max_speed = 2.0f;
    desc.jump_speed = 4.0f;
    HENKA_TEST_ASSERT(henka_character_controller_create(world, &desc, &controller) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_set_traversal(controller, 0.3f, 0.3f, true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_set_planar_velocity(
        controller, (henka_vec3){0.0f, 0.0f, -2.0f}) == HENKA_SUCCESS);
    for (size_t tick = 0U; tick < 180U; ++tick)
    {
        HENKA_TEST_ASSERT(henka_character_controller_prepare_step(controller) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_character_controller_sync_after_step(controller) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(henka_character_controller_get_state(controller, &state) == HENKA_SUCCESS);
    if (!state.grounded)
    {
        henka_physics_body_state body_state = {0};
        size_t contact_count = 0U;
        (void)henka_physics_body_get_state(world, state.body, &body_state);
        (void)henka_physics_world_get_contacts(world, &contact_count);
        (void)fprintf(stderr,
            "traversal walk lost support: y=%.6f vy=%.6f controller_grounded=%u body_grounded=%u contacts=%zu\n",
            state.transform.position.y, state.velocity.y, state.grounded ? 1U : 0U,
            body_state.grounded ? 1U : 0U, contact_count);
    }
    HENKA_TEST_ASSERT(state.grounded);
    const float before_jump_y = state.transform.position.y;
    HENKA_TEST_ASSERT(henka_character_controller_set_planar_velocity(
        controller, (henka_vec3){0.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_queue_jump(controller) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_prepare_step(controller) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_sync_after_step(controller) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_character_controller_get_state(controller, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(state.transform.position.y > before_jump_y + 0.01f);

    HENKA_TEST_ASSERT(henka_character_controller_destroy(controller) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_destroy(world, floor_id) == HENKA_SUCCESS);
    henka_physics_world_destroy(world);
}

void henka_test_character_controller(void)
{
    henka_test_character_controller_swept_step();
    henka_test_character_controller_moving_snap();
    henka_test_character_controller_keeps_grounding_after_traversal_walk();
    henka_test_character_controller_tangent_speed();
    henka_test_character_controller_continuous_wall();
    henka_test_character_controller_create_and_validate();
    henka_test_character_controller_moves_and_jumps();
    henka_test_character_controller_movement_tuning();
    henka_test_character_controller_air_control();
    henka_test_character_controller_teleport();
    henka_test_character_controller_slope_grounding();
    henka_test_character_controller_slides_along_wall();
    henka_test_character_controller_traverses_walkable_slope();
    henka_test_character_controller_follows_kinematic_platform();
    henka_test_character_controller_rotating_flat_platform(false);
    henka_test_character_controller_rotating_flat_platform(true);
    henka_test_character_controller_vertical_platform_velocity();
    henka_test_character_controller_preserves_kinematic_slope_climb();
    henka_test_character_controller_follows_vertical_kinematic_platform();
    henka_test_character_controller_syncs_linked_scene_entity();
    henka_test_character_controller_syncs_linked_hierarchy_entity();
    henka_test_character_controller_failure_boundaries();
}
