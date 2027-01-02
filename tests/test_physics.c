#include "test_suite.h"

#include <float.h>
#include <math.h>
#include <string.h>

#include <henka/core.h>
#include <henka/memory.h>
#include <henka/physics.h>

#include "../engine/src/core/memory_internal.h"
#include "../engine/src/core/physics_internal.h"
#include "../engine/src/scene/scene_internal.h"

typedef struct henka_test_physics_snapshot
{
    henka_physics_body_state body_states[2];
    henka_physics_contact contacts[4];
    henka_physics_event events[8];
    henka_transform scene_transform;
    size_t contact_count;
    size_t current_pair_count;
    size_t event_count;
    size_t previous_pair_count;
    float accumulator;
} henka_test_physics_snapshot;

static henka_physics_body_desc henka_test_physics_body(
    henka_physics_body_type type,
    henka_physics_collider_desc collider,
    henka_vec3 position)
{
    henka_physics_body_desc desc = {0};
    desc.type = type;
    desc.transform = henka_transform_identity();
    desc.transform.position = position;
    desc.mass = 1.0f;
    desc.material = henka_physics_material_default();
    desc.collider = collider;
    return desc;
}

static bool henka_test_physics_float_is_finite(float value)
{
    return value == value && value >= -FLT_MAX && value <= FLT_MAX;
}

static bool henka_test_has_event(const henka_physics_world* world, henka_physics_event_type type)
{
    size_t index;
    size_t count;
    const henka_physics_event* events = henka_physics_world_get_events(world, &count);
    for (index = 0U; index < count; ++index)
    {
        if (events[index].type == type)
        {
            return true;
        }
    }
    return false;
}

static size_t henka_test_count_pair_events(
    const henka_physics_world* world,
    henka_physics_event_type type,
    henka_physics_body_id first,
    henka_physics_body_id second)
{
    size_t index;
    size_t count;
    size_t matching_count;
    const henka_physics_event* events;

    events = henka_physics_world_get_events(world, &count);
    matching_count = 0U;
    for (index = 0U; index < count; ++index)
    {
        if (events[index].type == type &&
            ((events[index].contact.body_a == first &&
                events[index].contact.body_b == second) ||
                (events[index].contact.body_a == second &&
                    events[index].contact.body_b == first)))
        {
            ++matching_count;
        }
    }
    return matching_count;
}

static bool henka_test_capture_physics_snapshot(
    const henka_physics_world* world,
    henka_physics_body_id first,
    henka_physics_body_id second,
    const henka_scene* scene,
    henka_entity entity,
    henka_test_physics_snapshot* out_snapshot)
{
    const henka_physics_contact* contacts;
    const henka_physics_event* events;

    if (world == NULL || out_snapshot == NULL)
    {
        return false;
    }

    memset(out_snapshot, 0, sizeof(*out_snapshot));
    if (henka_physics_body_get_state(
            world,
            first,
            &out_snapshot->body_states[0]) != HENKA_SUCCESS ||
        henka_physics_body_get_state(
            world,
            second,
            &out_snapshot->body_states[1]) != HENKA_SUCCESS)
    {
        return false;
    }

    contacts = henka_physics_world_get_contacts(
        world,
        &out_snapshot->contact_count);
    events = henka_physics_world_get_events(
        world,
        &out_snapshot->event_count);
    if (out_snapshot->contact_count > 4U ||
        out_snapshot->event_count > 8U ||
        (out_snapshot->contact_count > 0U && contacts == NULL) ||
        (out_snapshot->event_count > 0U && events == NULL))
    {
        return false;
    }
    if (out_snapshot->contact_count > 0U)
    {
        memcpy(
            out_snapshot->contacts,
            contacts,
            sizeof(*contacts) * out_snapshot->contact_count);
    }
    if (out_snapshot->event_count > 0U)
    {
        memcpy(
            out_snapshot->events,
            events,
            sizeof(*events) * out_snapshot->event_count);
    }
    out_snapshot->current_pair_count =
        henka_physics_test_get_current_pair_count(world);
    out_snapshot->previous_pair_count =
        henka_physics_test_get_previous_pair_count(world);
    out_snapshot->accumulator =
        henka_physics_test_get_accumulator(world);
    if (scene != NULL &&
        henka_scene_get_entity_transform(
            scene,
            entity,
            &out_snapshot->scene_transform) != HENKA_SUCCESS)
    {
        return false;
    }
    return true;
}

static bool henka_test_physics_snapshots_equal(
    const henka_test_physics_snapshot* first,
    const henka_test_physics_snapshot* second)
{
    if (first == NULL || second == NULL ||
        first->contact_count != second->contact_count ||
        first->current_pair_count != second->current_pair_count ||
        first->event_count != second->event_count ||
        first->previous_pair_count != second->previous_pair_count ||
        first->accumulator != second->accumulator ||
        memcmp(
            first->body_states,
            second->body_states,
            sizeof(first->body_states)) != 0 ||
        memcmp(
            first->contacts,
            second->contacts,
            sizeof(first->contacts[0]) * first->contact_count) != 0 ||
        memcmp(
            first->events,
            second->events,
            sizeof(first->events[0]) * first->event_count) != 0 ||
        memcmp(
            &first->scene_transform,
            &second->scene_transform,
            sizeof(first->scene_transform)) != 0)
    {
        return false;
    }
    return true;
}

static void henka_test_physics_motion_and_materials(void)
{
    henka_physics_world* world;
    henka_physics_body_id ground;
    henka_physics_body_id dynamic;
    henka_physics_body_id stationary;
    henka_physics_body_id kinematic;
    henka_physics_body_desc desc;
    henka_physics_body_state state;
    int index;

    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_physics_world_get_fixed_timestep(world), 1.0f / 60.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_physics_world_get_gravity(world).y, -9.81f, 0.0001f);
    desc = henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC, henka_physics_collider_plane((henka_vec3){0.0f, 1.0f, 0.0f}, 0.0f), (henka_vec3){0.0f, 0.0f, 0.0f});
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &ground) == HENKA_SUCCESS);
    desc = henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC, henka_physics_collider_sphere(0.5f), (henka_vec3){0.0f, 2.0f, 0.0f});
    desc.material.linear_damping = 0.5f;
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &dynamic) == HENKA_SUCCESS);
    desc = henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC, henka_physics_collider_box((henka_vec3){0.5f, 0.5f, 0.5f}), (henka_vec3){3.0f, 3.0f, 0.0f});
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &stationary) == HENKA_SUCCESS);
    desc = henka_test_physics_body(HENKA_PHYSICS_BODY_KINEMATIC, henka_physics_collider_box((henka_vec3){0.5f, 0.5f, 0.5f}), (henka_vec3){5.0f, 3.0f, 0.0f});
    desc.linear_velocity.x = 1.0f;
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &kinematic) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(henka_physics_body_apply_impulse(world, dynamic, (henka_vec3){1.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_apply_force(world, dynamic, (henka_vec3){0.0f, 4.0f, 0.0f}) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_apply_torque(world, dynamic, (henka_vec3){0.0f, 0.0f, 2.0f}) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, dynamic, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(state.transform.position.y < 2.0f);
    HENKA_TEST_ASSERT(state.linear_velocity.x > 0.0f && state.linear_velocity.x < 1.0f);
    HENKA_TEST_ASSERT(state.angular_velocity.z > 0.0f);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, stationary, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.transform.position.y, 3.0f, 0.0001f);
    HENKA_TEST_ASSERT(henka_physics_body_set_collider(world, stationary, henka_physics_collider_sphere(0.8f)) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, stationary, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(state.collider.shape == HENKA_PHYSICS_SHAPE_SPHERE);
    HENKA_TEST_ASSERT(henka_physics_body_set_type(world, ground, HENKA_PHYSICS_BODY_DYNAMIC) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, kinematic, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(state.transform.position.x > 5.0f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.transform.position.y, 3.0f, 0.0001f);
    HENKA_TEST_ASSERT(henka_physics_body_set_type(world, stationary, HENKA_PHYSICS_BODY_DYNAMIC) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_clear_velocity(world, stationary) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, stationary, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(state.type == HENKA_PHYSICS_BODY_DYNAMIC);
    HENKA_TEST_ASSERT(state.transform.position.y < 3.0f);
    HENKA_TEST_ASSERT(henka_physics_body_set_type(world, stationary, HENKA_PHYSICS_BODY_KINEMATIC) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, stationary, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(state.type == HENKA_PHYSICS_BODY_KINEMATIC);

    for (index = 0; index < 180; ++index)
    {
        HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, dynamic, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(state.transform.position.y > 0.35f);
    HENKA_TEST_ASSERT(state.transform.position.y < 0.7f);
    HENKA_TEST_ASSERT(state.colliding || state.grounded);
    HENKA_TEST_ASSERT(henka_physics_world_get_contacts(world, NULL) != NULL);
    HENKA_TEST_ASSERT(henka_physics_world_reset(world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, dynamic, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.transform.position.y, 2.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.linear_velocity.y, 0.0f, 0.0001f);
    HENKA_TEST_ASSERT(henka_physics_body_destroy(world, dynamic) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, dynamic, &state) == HENKA_ERROR_INVALID_ARGUMENT);
    henka_physics_world_destroy(world);
}

static void henka_test_physics_direct_state_setters(void)
{
    henka_physics_world* world;
    henka_physics_body_id body;
    henka_physics_body_desc desc;
    henka_physics_body_state before;
    henka_physics_body_state after;
    henka_physics_material material;
    henka_physics_material invalid_material;
    henka_vec3 invalid_velocity;

    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(
        world,
        (henka_vec3){0.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);
    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_DYNAMIC,
        henka_physics_collider_sphere(0.5f),
        (henka_vec3){0.0f, 0.0f, 0.0f});
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &body) == HENKA_SUCCESS);

    material = henka_physics_material_default();
    material.restitution = 0.8f;
    material.static_friction = 0.9f;
    material.dynamic_friction = 0.7f;
    material.linear_damping = 0.2f;
    material.angular_damping = 0.3f;
    HENKA_TEST_ASSERT(henka_physics_body_set_material(world, body, material) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, body, &before) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(before.material.restitution, 0.8f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(before.material.static_friction, 0.9f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(before.material.dynamic_friction, 0.7f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(before.material.linear_damping, 0.2f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(before.material.angular_damping, 0.3f, 0.0001f);

    invalid_material = material;
    invalid_material.restitution = 1.01f;
    HENKA_TEST_ASSERT(henka_physics_body_set_material(
        world,
        body,
        invalid_material) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, body, &after) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(memcmp(&before, &after, sizeof(before)) == 0);
    HENKA_TEST_ASSERT(henka_physics_body_set_material(
        world,
        HENKA_INVALID_PHYSICS_BODY_ID,
        material) == HENKA_ERROR_INVALID_ARGUMENT);

    HENKA_TEST_ASSERT(henka_physics_body_set_angular_velocity(
        world,
        body,
        (henka_vec3){1.0f, -2.0f, 3.0f}) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, body, &before) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(before.angular_velocity.x, 1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(before.angular_velocity.y, -2.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(before.angular_velocity.z, 3.0f, 0.0001f);

    invalid_velocity = (henka_vec3){NAN, 0.0f, 0.0f};
    HENKA_TEST_ASSERT(henka_physics_body_set_angular_velocity(
        world,
        body,
        invalid_velocity) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, body, &after) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(memcmp(&before, &after, sizeof(before)) == 0);
    HENKA_TEST_ASSERT(henka_physics_body_set_angular_velocity(
        world,
        HENKA_INVALID_PHYSICS_BODY_ID,
        (henka_vec3){0.0f, 0.0f, 0.0f}) == HENKA_ERROR_INVALID_ARGUMENT);

    henka_physics_world_destroy(world);
}

static void henka_test_physics_world_configuration(void)
{
    henka_physics_world* world;
    henka_physics_body_desc desc;
    henka_physics_body_id body;
    henka_physics_body_state before;
    henka_physics_body_state after;
    henka_vec3 gravity;
    float fixed_timestep;

    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(
        world,
        (henka_vec3){1.0f, -2.0f, 3.0f}) == HENKA_SUCCESS);
    gravity = henka_physics_world_get_gravity(world);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(gravity.x, 1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(gravity.y, -2.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(gravity.z, 3.0f, 0.0001f);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(
        world,
        (henka_vec3){NAN, 0.0f, 0.0f}) == HENKA_ERROR_INVALID_ARGUMENT);
    gravity = henka_physics_world_get_gravity(world);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(gravity.x, 1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(gravity.y, -2.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(gravity.z, 3.0f, 0.0001f);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(
        NULL,
        (henka_vec3){0.0f, 0.0f, 0.0f}) == HENKA_ERROR_INVALID_ARGUMENT);

    HENKA_TEST_ASSERT(henka_physics_world_set_fixed_timestep(world, 0.25f) == HENKA_SUCCESS);
    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_KINEMATIC,
        henka_physics_collider_sphere(0.5f),
        (henka_vec3){0.0f, 0.0f, 0.0f});
    desc.linear_velocity.x = 1.0f;
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &body) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step(world, 0.1f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        henka_physics_test_get_accumulator(world),
        0.1f,
        0.000001f);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, body, &before) == HENKA_SUCCESS);
    fixed_timestep = henka_physics_world_get_fixed_timestep(world);
    HENKA_TEST_ASSERT(henka_physics_world_set_fixed_timestep(
        world,
        0.0f) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_physics_world_set_fixed_timestep(
        world,
        NAN) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_physics_world_set_fixed_timestep(
        world,
        1.0001f) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        henka_physics_world_get_fixed_timestep(world),
        fixed_timestep,
        0.000001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        henka_physics_test_get_accumulator(world),
        0.1f,
        0.000001f);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, body, &after) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(memcmp(&before, &after, sizeof(before)) == 0);

    HENKA_TEST_ASSERT(henka_physics_world_set_fixed_timestep(world, 0.5f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        henka_physics_world_get_fixed_timestep(world),
        0.5f,
        0.000001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        henka_physics_test_get_accumulator(world),
        0.0f,
        0.000001f);
    HENKA_TEST_ASSERT(henka_physics_world_get_gravity(NULL).x == 0.0f);
    HENKA_TEST_ASSERT(henka_physics_world_get_fixed_timestep(NULL) == 0.0f);
    henka_physics_world_destroy(world);
}

static void henka_test_physics_contacts_and_events(void)
{
    henka_physics_world* world;
    henka_physics_body_id first;
    henka_physics_body_id second;
    henka_physics_body_desc desc;
    henka_physics_body_state state;
    size_t count;

    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(world, (henka_vec3){0.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);
    desc = henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC, henka_physics_collider_sphere(1.0f), (henka_vec3){0.0f, 0.0f, 0.0f});
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &first) == HENKA_SUCCESS);
    desc = henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC, henka_physics_collider_sphere(1.0f), (henka_vec3){1.5f, 0.0f, 0.0f});
    desc.linear_velocity.x = -1.0f;
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &second) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_get_contacts(world, &count) != NULL && count == 1U);
    HENKA_TEST_ASSERT(henka_test_has_event(world, HENKA_PHYSICS_EVENT_COLLISION_ENTER));
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, first, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(state.transform.position.x < 0.0f);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_has_event(world, HENKA_PHYSICS_EVENT_COLLISION_STAY) ||
        henka_test_has_event(world, HENKA_PHYSICS_EVENT_COLLISION_EXIT));
    HENKA_TEST_ASSERT(henka_physics_body_set_transform(world, second, (henka_transform){{10.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f}}, true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_has_event(world, HENKA_PHYSICS_EVENT_COLLISION_EXIT));
    henka_physics_world_destroy(world);

    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(world, (henka_vec3){0.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);
    desc = henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC, henka_physics_collider_sphere(0.75f), (henka_vec3){0.0f, 0.0f, 0.0f});
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &first) == HENKA_SUCCESS);
    desc = henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC, henka_physics_collider_box((henka_vec3){1.0f, 1.0f, 1.0f}), (henka_vec3){0.0f, 0.0f, 0.0f});
    desc.collider.is_trigger = true;
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &second) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_has_event(world, HENKA_PHYSICS_EVENT_TRIGGER_ENTER));
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, first, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.transform.position.x, 0.0f, 0.0001f);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_has_event(world, HENKA_PHYSICS_EVENT_TRIGGER_STAY));
    state.transform.position.x = 4.0f;
    HENKA_TEST_ASSERT(henka_physics_body_set_transform(world, first, state.transform, true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_has_event(world, HENKA_PHYSICS_EVENT_TRIGGER_EXIT));
    henka_physics_world_destroy(world);
}

static void henka_test_physics_capsule_contacts_and_raycast(void)
{
    henka_physics_world* world;
    henka_physics_body_desc desc;
    henka_physics_body_id capsule;
    henka_physics_body_id floor;
    henka_physics_body_state state;
    henka_physics_raycast_hit hit;
    size_t count;

    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(
        world, (henka_vec3){0.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);
    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_DYNAMIC,
        henka_physics_collider_capsule(0.5f, 0.75f),
        (henka_vec3){0.0f, 1.2f, 0.0f});
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &capsule) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, capsule, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(state.collider.shape == HENKA_PHYSICS_SHAPE_CAPSULE);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.collider.data.capsule.radius, 0.5f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.collider.data.capsule.half_height, 0.75f, 0.0001f);
    HENKA_TEST_ASSERT(henka_physics_world_raycast(
        world,
        (henka_ray){{0.0f, 3.0f, 0.0f}, {0.0f, -1.0f, 0.0f}},
        10.0f,
        HENKA_PHYSICS_ALL_LAYERS,
        &hit) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(hit.hit && hit.body == capsule);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(hit.distance, 0.55f, 0.0001f);
    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_STATIC,
        henka_physics_collider_plane((henka_vec3){0.0f, 1.0f, 0.0f}, 0.0f),
        (henka_vec3){0.0f, 0.0f, 0.0f});
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &floor) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_get_contacts(world, &count) != NULL && count == 1U);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, capsule, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(state.grounded && state.transform.position.y > 1.2f);
    henka_physics_world_destroy(world);

    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(
        world, (henka_vec3){0.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);
    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_DYNAMIC,
        henka_physics_collider_capsule(0.5f, 0.5f),
        (henka_vec3){0.75f, 0.6f, 0.0f});
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &capsule) == HENKA_SUCCESS);
    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_STATIC,
        henka_physics_collider_box((henka_vec3){0.5f, 0.5f, 0.5f}),
        (henka_vec3){1.0f, 0.5f, 0.0f});
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &floor) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_get_contacts(world, &count) != NULL && count == 1U);
    henka_physics_world_destroy(world);

    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(
        world, (henka_vec3){0.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);
    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_STATIC,
        henka_physics_collider_capsule(0.5f, 0.5f),
        (henka_vec3){0.0f, 0.0f, 0.0f});
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &capsule) == HENKA_SUCCESS);
    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_DYNAMIC,
        henka_physics_collider_capsule(0.5f, 0.5f),
        (henka_vec3){0.75f, 0.0f, 0.0f});
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &floor) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_get_contacts(world, &count) != NULL && count == 1U);
    henka_physics_world_destroy(world);

    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_STATIC,
        henka_physics_collider_capsule(0.5f, 0.75f),
        (henka_vec3){0.0f, 0.0f, 0.0f});
    desc.collider.data.capsule.half_height = -1.0f;
    HENKA_TEST_ASSERT(henka_physics_body_create(
        world, &desc, &capsule) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(capsule == HENKA_INVALID_PHYSICS_BODY_ID);
    desc.collider.data.capsule.half_height = 0.75f;
    desc.transform.rotation = henka_quat_from_axis_angle(
        (henka_vec3){1.0f, 0.0f, 0.0f}, 45.0f * HENKA_DEG_TO_RAD);
    HENKA_TEST_ASSERT(henka_physics_body_create(
        world, &desc, &capsule) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(capsule == HENKA_INVALID_PHYSICS_BODY_ID);
    desc.transform.rotation = henka_quat_from_axis_angle(
        (henka_vec3){0.0f, 1.0f, 0.0f}, 90.0f * HENKA_DEG_TO_RAD);
    HENKA_TEST_ASSERT(henka_physics_body_create(
        world, &desc, &capsule) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_destroy(world, capsule) == HENKA_SUCCESS);
    henka_physics_world_destroy(world);
}

static void henka_test_physics_capsule_box_separation(void)
{
    henka_physics_world* world = NULL;
    henka_physics_body_desc desc;
    henka_physics_body_id capsule;
    henka_physics_body_id wall;
    henka_physics_body_state state;
    const henka_physics_contact* contacts;
    size_t contact_count;

    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(
        world, (henka_vec3){0.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);
    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_DYNAMIC,
        henka_physics_collider_capsule(0.5f, 0.75f),
        (henka_vec3){0.0f, 0.0f, 0.0f});
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &capsule) == HENKA_SUCCESS);
    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_STATIC,
        henka_physics_collider_box((henka_vec3){0.25f, 2.0f, 10.0f}),
        (henka_vec3){2.0f, 0.0f, 0.0f});
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &wall) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    contacts = henka_physics_world_get_contacts(world, &contact_count);
    HENKA_TEST_ASSERT(contacts == NULL && contact_count == 0U);

    state = (henka_physics_body_state){0};
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, capsule, &state) == HENKA_SUCCESS);
    state.transform.position.x = 1.5f;
    HENKA_TEST_ASSERT(henka_physics_body_set_transform(
        world, capsule, state.transform, true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    contacts = henka_physics_world_get_contacts(world, &contact_count);
    HENKA_TEST_ASSERT(contacts != NULL && contact_count == 1U);
    HENKA_TEST_ASSERT(contacts[0].body_a == capsule);
    HENKA_TEST_ASSERT(contacts[0].body_b == wall);
    HENKA_TEST_ASSERT(contacts[0].normal.x > 0.9f);

    henka_physics_world_destroy(world);
}

static void henka_test_physics_axis_aligned_box_rotation_boundary(void)
{
    henka_physics_world* world = NULL;
    henka_physics_body_desc desc;
    henka_physics_body_id body = HENKA_INVALID_PHYSICS_BODY_ID;
    henka_physics_body_state before;
    henka_physics_body_state after;

    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_STATIC,
        henka_physics_collider_box((henka_vec3){1.0f, 0.5f, 0.75f}),
        (henka_vec3){0.0f, 1.0f, 0.0f});
    desc.transform.rotation = henka_quat_from_axis_angle(
        (henka_vec3){0.0f, 1.0f, 0.0f},
        45.0f * HENKA_DEG_TO_RAD);
    HENKA_TEST_ASSERT(henka_physics_body_create(
        world,
        &desc,
        &body) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(body == HENKA_INVALID_PHYSICS_BODY_ID);

    desc.transform.rotation = henka_quat_identity();
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &body) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, body, &before) == HENKA_SUCCESS);
    desc.transform = before.transform;
    desc.transform.rotation = henka_quat_from_axis_angle(
        (henka_vec3){0.0f, 1.0f, 0.0f},
        30.0f * HENKA_DEG_TO_RAD);
    HENKA_TEST_ASSERT(henka_physics_body_set_transform(
        world,
        body,
        desc.transform,
        false) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, body, &after) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(memcmp(&before, &after, sizeof(before)) == 0);

    henka_physics_world_destroy(world);
}

static void henka_test_physics_shape_pairs_and_raycast(void)
{
    henka_physics_world* world;
    henka_physics_body_desc desc;
    henka_physics_body_id sphere;
    henka_physics_body_id box;
    henka_physics_body_id plane;
    henka_physics_raycast_hit hit;
    henka_physics_debug_shape debug_shape;
    size_t count;

    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(world, (henka_vec3){0.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);
    desc = henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC, henka_physics_collider_sphere(0.5f), (henka_vec3){0.0f, 0.4f, 0.0f});
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &sphere) == HENKA_SUCCESS);
    desc = henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC, henka_physics_collider_box((henka_vec3){1.0f, 1.0f, 1.0f}), (henka_vec3){2.0f, 0.4f, 0.0f});
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &box) == HENKA_SUCCESS);
    desc = henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC, henka_physics_collider_plane((henka_vec3){0.0f, 1.0f, 0.0f}, 0.0f), (henka_vec3){0.0f, 0.0f, 0.0f});
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &plane) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_get_contacts(world, &count) != NULL && count >= 1U);
    HENKA_TEST_ASSERT(henka_physics_world_raycast(world, (henka_ray){{0.0f, 0.4f, 3.0f}, {0.0f, 0.0f, -1.0f}}, 10.0f, HENKA_PHYSICS_ALL_LAYERS, &hit) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(hit.hit && hit.body == sphere);
    HENKA_TEST_ASSERT(henka_physics_world_raycast(world, (henka_ray){{2.0f, 0.4f, 3.0f}, {0.0f, 0.0f, -1.0f}}, 10.0f, HENKA_PHYSICS_ALL_LAYERS, &hit) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(hit.hit && hit.body == box);
    HENKA_TEST_ASSERT(henka_physics_world_raycast(world, (henka_ray){{8.0f, 4.0f, 0.0f}, {0.0f, -1.0f, 0.0f}}, 10.0f, HENKA_PHYSICS_ALL_LAYERS, &hit) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(hit.hit && hit.body == plane);
    HENKA_TEST_ASSERT(henka_physics_world_raycast(world, (henka_ray){{8.0f, 4.0f, 0.0f}, {0.0f, 1.0f, 0.0f}}, 2.0f, HENKA_PHYSICS_ALL_LAYERS, &hit) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!hit.hit);
    HENKA_TEST_ASSERT(henka_physics_world_get_debug_shape_count(world) == 3U);
    HENKA_TEST_ASSERT(henka_physics_world_get_debug_shape(world, 0U, &debug_shape) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(debug_shape.body == sphere);
    henka_physics_world_destroy(world);
}

static void henka_test_physics_static_only_shape_boundaries(void)
{
    henka_physics_world* world;
    henka_physics_body_desc desc;
    henka_physics_body_id body = HENKA_INVALID_PHYSICS_BODY_ID;
    henka_physics_body_id plane = HENKA_INVALID_PHYSICS_BODY_ID;
    henka_physics_body_id heightfield = HENKA_INVALID_PHYSICS_BODY_ID;
    henka_physics_body_state state;
    size_t count;
    int32_t heights[4] = {0, 0, 0, 0};

    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(
        world,
        (henka_vec3){0.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);

    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_DYNAMIC,
        henka_physics_collider_plane((henka_vec3){0.0f, 1.0f, 0.0f}, 0.0f),
        (henka_vec3){0.0f, 0.0f, 0.0f});
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &body) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(body == HENKA_INVALID_PHYSICS_BODY_ID);
    HENKA_TEST_ASSERT(henka_physics_world_get_body_count(world) == 0U);

    desc.type = HENKA_PHYSICS_BODY_KINEMATIC;
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &body) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(body == HENKA_INVALID_PHYSICS_BODY_ID);
    HENKA_TEST_ASSERT(henka_physics_world_get_body_count(world) == 0U);

    desc.type = HENKA_PHYSICS_BODY_STATIC;
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &plane) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_set_type(
        world,
        plane,
        HENKA_PHYSICS_BODY_DYNAMIC) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, plane, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(state.type == HENKA_PHYSICS_BODY_STATIC);

    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_DYNAMIC,
        henka_physics_collider_heightfield(
            2U,
            2U,
            1.0f,
            heights,
            (henka_vec3){0.0f, 0.0f, 0.0f}),
        (henka_vec3){0.0f, 0.0f, 0.0f});
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &body) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(body == HENKA_INVALID_PHYSICS_BODY_ID);
    HENKA_TEST_ASSERT(henka_physics_world_get_body_count(world) == 1U);

    desc.type = HENKA_PHYSICS_BODY_KINEMATIC;
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &body) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(body == HENKA_INVALID_PHYSICS_BODY_ID);
    HENKA_TEST_ASSERT(henka_physics_world_get_body_count(world) == 1U);

    desc.type = HENKA_PHYSICS_BODY_STATIC;
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &heightfield) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_set_type(
        world,
        heightfield,
        HENKA_PHYSICS_BODY_KINEMATIC) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, heightfield, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(state.type == HENKA_PHYSICS_BODY_STATIC);

    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    (void)henka_physics_world_get_contacts(world, &count);
    HENKA_TEST_ASSERT(count == 0U);
    HENKA_TEST_ASSERT(henka_physics_world_get_body_count(world) == 2U);
    henka_physics_world_destroy(world);
}

static void henka_test_physics_shape_pair(
    henka_physics_collider_desc first_collider,
    henka_vec3 first_position,
    henka_physics_collider_desc second_collider,
    henka_vec3 second_position)
{
    henka_physics_world* world;
    henka_physics_body_desc desc;
    henka_physics_body_id body;
    size_t count;
    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(world, (henka_vec3){0.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);
    desc = henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC, first_collider, first_position);
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &body) == HENKA_SUCCESS);
    desc = henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC, second_collider, second_position);
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &body) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    (void)henka_physics_world_get_contacts(world, &count);
    HENKA_TEST_ASSERT(count == 1U);
    henka_physics_world_destroy(world);
}

static void henka_test_physics_kinematic_static_surface_shape_pair(
    henka_physics_collider_desc surface_collider,
    henka_physics_collider_desc shape_collider,
    henka_vec3 shape_position)
{
    henka_physics_world* world;
    henka_physics_body_desc desc;
    henka_physics_body_id shape_body;
    henka_physics_body_id surface_body;
    henka_physics_body_state shape_state;
    const henka_physics_contact* contacts;
    size_t count;

    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(
        world,
        (henka_vec3){0.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);
    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_KINEMATIC,
        shape_collider,
        shape_position);
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &shape_body) == HENKA_SUCCESS);
    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_STATIC,
        surface_collider,
        (henka_vec3){0.0f, 0.0f, 0.0f});
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &surface_body) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, shape_body, &shape_state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(shape_state.type == HENKA_PHYSICS_BODY_KINEMATIC);
    HENKA_TEST_ASSERT(shape_state.colliding);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        shape_state.transform.position.y,
        shape_position.y,
        0.0001f);
    contacts = henka_physics_world_get_contacts(world, &count);
    HENKA_TEST_ASSERT(contacts != NULL && count == 1U);
    if (contacts != NULL && count == 1U)
    {
        HENKA_TEST_ASSERT(
            (contacts[0].body_a == shape_body && contacts[0].body_b == surface_body) ||
            (contacts[0].body_a == surface_body && contacts[0].body_b == shape_body));
    }
    henka_physics_world_destroy(world);
}

static void henka_test_physics_kinematic_static_surface_shape_pairs(void)
{
    int32_t heights[9] = {0};
    const henka_physics_collider_desc plane =
        henka_physics_collider_plane((henka_vec3){0.0f, 1.0f, 0.0f}, 0.0f);
    const henka_physics_collider_desc heightfield = henka_physics_collider_heightfield(
        3U,
        3U,
        1.0f,
        heights,
        (henka_vec3){0.0f, 0.0f, 0.0f});

    henka_test_physics_kinematic_static_surface_shape_pair(
        plane,
        henka_physics_collider_sphere(0.5f),
        (henka_vec3){0.0f, 0.4f, 0.0f});
    henka_test_physics_kinematic_static_surface_shape_pair(
        plane,
        henka_physics_collider_capsule(0.5f, 0.5f),
        (henka_vec3){0.0f, 0.25f, 0.0f});
    henka_test_physics_kinematic_static_surface_shape_pair(
        plane,
        henka_physics_collider_box((henka_vec3){0.5f, 0.5f, 0.5f}),
        (henka_vec3){0.0f, 0.25f, 0.0f});
    henka_test_physics_kinematic_static_surface_shape_pair(
        heightfield,
        henka_physics_collider_sphere(0.5f),
        (henka_vec3){1.0f, 0.4f, 1.0f});
    henka_test_physics_kinematic_static_surface_shape_pair(
        heightfield,
        henka_physics_collider_capsule(0.5f, 0.5f),
        (henka_vec3){1.0f, 0.25f, 1.0f});
    henka_test_physics_kinematic_static_surface_shape_pair(
        heightfield,
        henka_physics_collider_box((henka_vec3){0.5f, 0.5f, 0.5f}),
        (henka_vec3){1.0f, 0.25f, 1.0f});
}

static henka_physics_collider_desc henka_test_triangle_mesh_collider(
    const henka_vec3* vertices,
    uint32_t vertex_count,
    const uint32_t* indices,
    uint32_t index_count)
{
    henka_physics_collider_desc collider = {0};
    collider.shape = HENKA_PHYSICS_SHAPE_TRIANGLE_MESH;
    collider.data.triangle_mesh.vertices = vertices;
    collider.data.triangle_mesh.vertex_count = vertex_count;
    collider.data.triangle_mesh.indices = indices;
    collider.data.triangle_mesh.index_count = index_count;
    collider.layer = 1U;
    collider.mask = HENKA_PHYSICS_ALL_LAYERS;
    return collider;
}

static void henka_test_physics_triangle_mesh_contract(void)
{
    const henka_vec3 vertices[4] = {
        {-2.0f, 0.0f, -2.0f},
        {2.0f, 0.0f, -2.0f},
        {2.0f, 0.0f, 2.0f},
        {-2.0f, 0.0f, 2.0f}};
    const uint32_t indices[6] = {0U, 1U, 2U, 0U, 2U, 3U};
    const uint32_t out_of_range_indices[6] = {0U, 1U, 4U, 0U, 2U, 3U};
    const uint32_t degenerate_indices[6] = {0U, 1U, 1U, 0U, 2U, 3U};
    const henka_vec3 replacement_vertices[3] = {
        {-3.0f, 0.25f, -3.0f},
        {3.0f, 0.25f, -3.0f},
        {0.0f, 0.25f, 3.0f}};
    const uint32_t replacement_indices[3] = {0U, 1U, 2U};
    henka_physics_collider_desc collider;
    henka_physics_body_desc desc;
    henka_physics_body_state state;
    henka_physics_body_state before_failed_replace;
    henka_physics_body_id mesh_body = HENKA_INVALID_PHYSICS_BODY_ID;
    henka_physics_body_id sphere_body = HENKA_INVALID_PHYSICS_BODY_ID;
    henka_physics_world* world;
    henka_physics_raycast_hit hit;
    const henka_physics_contact* contacts;
    henka_result result;
    size_t contact_count;
    size_t allocations_before_failure;

    collider = henka_test_triangle_mesh_collider(
        vertices,
        4U,
        indices,
        6U);
    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_STATIC,
        collider,
        (henka_vec3){0.0f, 0.0f, 0.0f});
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &mesh_body) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(mesh_body != HENKA_INVALID_PHYSICS_BODY_ID);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, mesh_body, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(state.collider.shape == HENKA_PHYSICS_SHAPE_TRIANGLE_MESH);
    HENKA_TEST_ASSERT(state.collider.data.triangle_mesh.vertex_count == 4U);
    HENKA_TEST_ASSERT(state.collider.data.triangle_mesh.index_count == 6U);
    HENKA_TEST_ASSERT(state.collider.data.triangle_mesh.vertices != vertices);
    HENKA_TEST_ASSERT(state.collider.data.triangle_mesh.indices != indices);
    HENKA_TEST_ASSERT(strcmp(
        henka_physics_shape_type_get_label(HENKA_PHYSICS_SHAPE_TRIANGLE_MESH),
        "Triangle Mesh") == 0);

    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_DYNAMIC,
        henka_physics_collider_sphere(0.5f),
        (henka_vec3){0.0f, 0.4f, 0.0f});
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &sphere_body) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    contacts = henka_physics_world_get_contacts(world, &contact_count);
    HENKA_TEST_ASSERT(contacts != NULL && contact_count == 1U);
    HENKA_TEST_ASSERT(contacts[0].body_a == mesh_body && contacts[0].body_b == sphere_body);
    HENKA_TEST_ASSERT(contacts[0].normal.y > 0.9f);
    HENKA_TEST_ASSERT(contacts[0].penetration > 0.09f);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, sphere_body, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(state.grounded);

    HENKA_TEST_ASSERT(henka_physics_world_raycast(
        world,
        (henka_ray){{1.5f, 2.0f, 0.0f}, {0.0f, -1.0f, 0.0f}},
        10.0f,
        HENKA_PHYSICS_ALL_LAYERS,
        &hit) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(hit.hit && hit.body == mesh_body);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(hit.distance, 2.0f, 0.0001f);
    HENKA_TEST_ASSERT(hit.normal.y > 0.9f);

    HENKA_TEST_ASSERT(henka_physics_body_get_state(
        world,
        mesh_body,
        &before_failed_replace) == HENKA_SUCCESS);
    collider = henka_test_triangle_mesh_collider(
        vertices,
        4U,
        out_of_range_indices,
        6U);
    HENKA_TEST_ASSERT(henka_physics_body_set_collider(
        world,
        mesh_body,
        collider) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, mesh_body, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(state.collider.shape == before_failed_replace.collider.shape);
    HENKA_TEST_ASSERT(state.collider.data.triangle_mesh.vertices ==
        before_failed_replace.collider.data.triangle_mesh.vertices);
    HENKA_TEST_ASSERT(state.collider.data.triangle_mesh.indices ==
        before_failed_replace.collider.data.triangle_mesh.indices);

    allocations_before_failure = henka_memory_get_allocation_count();
    henka_memory_test_fail_after(0U);
    result = henka_physics_body_set_collider(
        world,
        mesh_body,
        henka_test_triangle_mesh_collider(
            replacement_vertices,
            3U,
            replacement_indices,
            3U));
    henka_memory_test_disable_failures();
    HENKA_TEST_ASSERT(result == HENKA_ERROR_OUT_OF_MEMORY);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count() == allocations_before_failure);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, mesh_body, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(state.collider.shape == before_failed_replace.collider.shape);
    HENKA_TEST_ASSERT(state.collider.data.triangle_mesh.vertices ==
        before_failed_replace.collider.data.triangle_mesh.vertices);
    HENKA_TEST_ASSERT(state.collider.data.triangle_mesh.indices ==
        before_failed_replace.collider.data.triangle_mesh.indices);

    collider = henka_test_triangle_mesh_collider(
        replacement_vertices,
        3U,
        replacement_indices,
        3U);
    HENKA_TEST_ASSERT(henka_physics_body_set_collider(
        world,
        mesh_body,
        collider) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, mesh_body, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(state.collider.data.triangle_mesh.vertex_count == 3U);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        state.collider.data.triangle_mesh.vertices[0].y,
        0.25f,
        0.0001f);
    HENKA_TEST_ASSERT(henka_physics_body_set_type(
        world,
        mesh_body,
        HENKA_PHYSICS_BODY_DYNAMIC) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, mesh_body, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(state.type == HENKA_PHYSICS_BODY_STATIC);
    henka_physics_world_destroy(world);

    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    collider = henka_test_triangle_mesh_collider(NULL, 4U, indices, 6U);
    desc = henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC, collider, (henka_vec3){0.0f, 0.0f, 0.0f});
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &mesh_body) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_physics_world_get_body_count(world) == 0U);

    collider = henka_test_triangle_mesh_collider(vertices, 4U, out_of_range_indices, 6U);
    desc.collider = collider;
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &mesh_body) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_physics_world_get_body_count(world) == 0U);

    collider = henka_test_triangle_mesh_collider(vertices, 4U, degenerate_indices, 6U);
    desc.collider = collider;
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &mesh_body) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_physics_world_get_body_count(world) == 0U);

    desc.type = HENKA_PHYSICS_BODY_DYNAMIC;
    collider = henka_test_triangle_mesh_collider(vertices, 4U, indices, 6U);
    desc.collider = collider;
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &mesh_body) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_physics_world_get_body_count(world) == 0U);
    henka_physics_world_destroy(world);
}

static void henka_test_physics_triangle_mesh_shape_pairs(void)
{
    const henka_vec3 vertices[4] = {
        {-2.0f, 0.0f, -2.0f},
        {2.0f, 0.0f, -2.0f},
        {2.0f, 0.0f, 2.0f},
        {-2.0f, 0.0f, 2.0f}};
    const uint32_t indices[6] = {0U, 1U, 2U, 0U, 2U, 3U};
    henka_physics_collider_desc mesh_collider;
    henka_physics_body_desc desc;
    henka_physics_body_id shape_body = HENKA_INVALID_PHYSICS_BODY_ID;
    henka_physics_body_id mesh_body = HENKA_INVALID_PHYSICS_BODY_ID;
    henka_physics_world* world = NULL;
    const henka_physics_contact* contacts;
    size_t contact_count;

    mesh_collider = henka_test_triangle_mesh_collider(
        vertices,
        4U,
        indices,
        6U);

    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_DYNAMIC,
        henka_physics_collider_box((henka_vec3){0.5f, 0.5f, 0.5f}),
        (henka_vec3){0.0f, 0.25f, 0.0f});
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &shape_body) == HENKA_SUCCESS);
    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_STATIC,
        mesh_collider,
        (henka_vec3){0.0f, 0.0f, 0.0f});
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &mesh_body) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    contacts = henka_physics_world_get_contacts(world, &contact_count);
    HENKA_TEST_ASSERT(contacts != NULL && contact_count == 1U);
    if (contacts != NULL && contact_count == 1U)
    {
        HENKA_TEST_ASSERT(contacts[0].body_a == shape_body);
        HENKA_TEST_ASSERT(contacts[0].body_b == mesh_body);
        HENKA_TEST_ASSERT(contacts[0].normal.y < -0.9f);
        HENKA_TEST_ASSERT(contacts[0].penetration > 0.2f);
    }
    henka_physics_world_destroy(world);

    world = NULL;
    shape_body = HENKA_INVALID_PHYSICS_BODY_ID;
    mesh_body = HENKA_INVALID_PHYSICS_BODY_ID;
    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_DYNAMIC,
        henka_physics_collider_capsule(0.5f, 0.5f),
        (henka_vec3){0.0f, 0.25f, 0.0f});
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &shape_body) == HENKA_SUCCESS);
    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_STATIC,
        mesh_collider,
        (henka_vec3){0.0f, 0.0f, 0.0f});
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &mesh_body) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    contacts = henka_physics_world_get_contacts(world, &contact_count);
    HENKA_TEST_ASSERT(contacts != NULL && contact_count == 1U);
    if (contacts != NULL && contact_count == 1U)
    {
        HENKA_TEST_ASSERT(contacts[0].body_a == shape_body);
        HENKA_TEST_ASSERT(contacts[0].body_b == mesh_body);
        HENKA_TEST_ASSERT(contacts[0].normal.y < -0.9f);
        HENKA_TEST_ASSERT(contacts[0].penetration > 0.2f);
    }
    henka_physics_world_destroy(world);

    world = NULL;
    shape_body = HENKA_INVALID_PHYSICS_BODY_ID;
    mesh_body = HENKA_INVALID_PHYSICS_BODY_ID;
    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_DYNAMIC,
        henka_physics_collider_capsule(0.5f, 0.0f),
        (henka_vec3){0.0f, 0.25f, 0.0f});
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &shape_body) == HENKA_SUCCESS);
    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_STATIC,
        mesh_collider,
        (henka_vec3){0.0f, 0.0f, 0.0f});
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &mesh_body) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    contacts = henka_physics_world_get_contacts(world, &contact_count);
    HENKA_TEST_ASSERT(contacts != NULL && contact_count == 1U);
    if (contacts != NULL && contact_count == 1U)
    {
        HENKA_TEST_ASSERT(contacts[0].body_a == shape_body);
        HENKA_TEST_ASSERT(contacts[0].body_b == mesh_body);
        HENKA_TEST_ASSERT(contacts[0].normal.y < -0.9f);
        HENKA_TEST_ASSERT(contacts[0].penetration > 0.2f);
    }
    henka_physics_world_destroy(world);
}

static void henka_test_physics_triangle_mesh_kinematic_shape_pair(
    henka_physics_collider_desc shape_collider)
{
    const henka_vec3 vertices[4] = {
        {-2.0f, 0.0f, -2.0f},
        {2.0f, 0.0f, -2.0f},
        {2.0f, 0.0f, 2.0f},
        {-2.0f, 0.0f, 2.0f}};
    const uint32_t indices[6] = {0U, 1U, 2U, 0U, 2U, 3U};
    henka_physics_world* world = NULL;
    henka_physics_body_desc desc;
    henka_physics_body_id shape_body = HENKA_INVALID_PHYSICS_BODY_ID;
    henka_physics_body_id mesh_body = HENKA_INVALID_PHYSICS_BODY_ID;
    henka_physics_body_state shape_state;
    henka_physics_collider_desc mesh_collider =
        henka_test_triangle_mesh_collider(vertices, 4U, indices, 6U);
    const henka_physics_contact* contacts;
    size_t contact_count;

    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_KINEMATIC,
        shape_collider,
        (henka_vec3){0.0f, 0.25f, 0.0f});
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &shape_body) == HENKA_SUCCESS);
    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_STATIC,
        mesh_collider,
        (henka_vec3){0.0f, 0.0f, 0.0f});
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &mesh_body) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, shape_body, &shape_state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(shape_state.type == HENKA_PHYSICS_BODY_KINEMATIC);
    contacts = henka_physics_world_get_contacts(world, &contact_count);
    HENKA_TEST_ASSERT(contacts != NULL && contact_count == 1U);
    if (contacts != NULL && contact_count == 1U)
    {
        HENKA_TEST_ASSERT(contacts[0].body_a == shape_body);
        HENKA_TEST_ASSERT(contacts[0].body_b == mesh_body);
        HENKA_TEST_ASSERT(contacts[0].normal.y < -0.9f);
        HENKA_TEST_ASSERT(contacts[0].penetration > 0.2f);
    }
    henka_physics_world_destroy(world);
}

static void henka_test_physics_pair_filters_and_response(void)
{
    henka_physics_world* world;
    henka_physics_body_desc desc;
    henka_physics_body_id ground;
    henka_physics_body_id dynamic;
    henka_physics_body_state state;
    henka_transform before;
    size_t count;
    int index;

    henka_test_physics_shape_pair(
        henka_physics_collider_sphere(0.75f), (henka_vec3){0.0f, 0.0f, 0.0f},
        henka_physics_collider_box((henka_vec3){0.75f, 0.75f, 0.75f}), (henka_vec3){0.9f, 0.0f, 0.0f});
    henka_test_physics_shape_pair(
        henka_physics_collider_box((henka_vec3){0.75f, 0.75f, 0.75f}), (henka_vec3){0.0f, 0.0f, 0.0f},
        henka_physics_collider_box((henka_vec3){0.75f, 0.75f, 0.75f}), (henka_vec3){1.0f, 0.0f, 0.0f});
    henka_test_physics_shape_pair(
        henka_physics_collider_box((henka_vec3){0.5f, 0.5f, 0.5f}), (henka_vec3){0.0f, 0.3f, 0.0f},
        henka_physics_collider_plane((henka_vec3){0.0f, 1.0f, 0.0f}, 0.0f), (henka_vec3){0.0f, 0.0f, 0.0f});

    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(world, (henka_vec3){0.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);
    desc = henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC, henka_physics_collider_sphere(1.0f), (henka_vec3){0.0f, 0.0f, 0.0f});
    desc.collider.layer = 1U;
    desc.collider.mask = 1U;
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &ground) == HENKA_SUCCESS);
    desc = henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC, henka_physics_collider_sphere(1.0f), (henka_vec3){1.0f, 0.0f, 0.0f});
    desc.collider.layer = 2U;
    desc.collider.mask = 2U;
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &dynamic) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    (void)henka_physics_world_get_contacts(world, &count);
    HENKA_TEST_ASSERT(count == 0U);
    henka_physics_world_destroy(world);

    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(world, (henka_vec3){0.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);
    desc = henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC, henka_physics_collider_box((henka_vec3){1.0f, 1.0f, 1.0f}), (henka_vec3){0.0f, 0.0f, 0.0f});
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &ground) == HENKA_SUCCESS);
    desc.transform.position.x = 0.5f;
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &dynamic) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    (void)henka_physics_world_get_contacts(world, &count);
    HENKA_TEST_ASSERT(count == 0U);
    henka_physics_world_destroy(world);

    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    desc = henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC, henka_physics_collider_sphere(0.5f), (henka_vec3){0.0f, 2.0f, 0.0f});
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &dynamic) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, dynamic, &state) == HENKA_SUCCESS);
    before = state.transform;
    HENKA_TEST_ASSERT(henka_physics_world_step(world, (1.0f / 60.0f) * 0.5f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, dynamic, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.transform.position.y, before.position.y, 0.0001f);
    HENKA_TEST_ASSERT(henka_physics_world_step(world, (1.0f / 60.0f) * 0.5f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, dynamic, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(state.transform.position.y < before.position.y);
    henka_physics_world_destroy(world);

    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    desc = henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC, henka_physics_collider_plane((henka_vec3){0.0f, 1.0f, 0.0f}, 0.0f), (henka_vec3){0.0f, 0.0f, 0.0f});
    desc.material.dynamic_friction = 1.0f;
    desc.material.static_friction = 1.0f;
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &ground) == HENKA_SUCCESS);
    desc = henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC, henka_physics_collider_box((henka_vec3){0.5f, 0.5f, 0.5f}), (henka_vec3){0.0f, 0.45f, 0.0f});
    desc.linear_velocity = (henka_vec3){3.0f, -1.0f, 0.0f};
    desc.material.dynamic_friction = 1.0f;
    desc.material.static_friction = 1.0f;
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &dynamic) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, dynamic, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(state.linear_velocity.x < 3.0f);
    henka_physics_world_destroy(world);

    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    desc = henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC, henka_physics_collider_plane((henka_vec3){0.0f, 1.0f, 0.0f}, 0.0f), (henka_vec3){0.0f, 0.0f, 0.0f});
    desc.material.restitution = 0.9f;
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &ground) == HENKA_SUCCESS);
    desc = henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC, henka_physics_collider_sphere(0.5f), (henka_vec3){0.0f, 1.0f, 0.0f});
    desc.material.restitution = 0.9f;
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &dynamic) == HENKA_SUCCESS);
    for (index = 0; index < 60; ++index)
    {
        HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, dynamic, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(state.transform.position.y > 0.5f || state.linear_velocity.y > 0.0f);
    henka_physics_world_destroy(world);
}

static void henka_test_physics_scene_link(void)
{
    henka_scene* scene;
    henka_entity entity;
    henka_entity replacement;
    henka_physics_world* world;
    henka_physics_body_desc desc;
    henka_physics_body_id body;
    henka_transform replacement_transform;
    henka_transform transform;

    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Physics Body");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    desc = henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC, henka_physics_collider_sphere(0.5f), (henka_vec3){0.0f, 2.0f, 0.0f});
    desc.linked_scene = scene;
    desc.linked_entity = entity;
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &body) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_transform(scene, entity, &transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(transform.position.y < 2.0f);
    HENKA_TEST_ASSERT(!henka_scene_is_entity_helper(scene, entity));
    HENKA_TEST_ASSERT(henka_physics_world_reset(world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_transform(scene, entity, &transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(transform.position.y, 2.0f, 0.0001f);

    henka_scene_destroy_entity(scene, entity);
    replacement = henka_scene_create_entity_named(
        scene,
        "Replacement Physics Body");
    HENKA_TEST_ASSERT(replacement != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(replacement != entity);
    HENKA_TEST_ASSERT(!henka_scene_is_entity_valid(scene, entity));

    replacement_transform = henka_transform_identity();
    replacement_transform.position =
        (henka_vec3){12.0f, 34.0f, 56.0f};
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(
        scene,
        replacement,
        replacement_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_transform(
        scene,
        replacement,
        &replacement_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        replacement_transform.position.x,
        12.0f,
        0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        replacement_transform.position.y,
        34.0f,
        0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        replacement_transform.position.z,
        56.0f,
        0.0001f);

    henka_physics_world_destroy(world);
    henka_scene_destroy(scene);
}

static void henka_test_physics_scene_link_hierarchy(void)
{
    henka_scene* scene = NULL;
    henka_physics_world* world = NULL;
    henka_entity parent = HENKA_INVALID_ENTITY;
    henka_entity child = HENKA_INVALID_ENTITY;
    henka_physics_body_desc desc;
    henka_physics_body_id body = HENKA_INVALID_PHYSICS_BODY_ID;
    henka_physics_body_state body_state;
    henka_transform parent_transform = henka_transform_identity();
    henka_transform child_transform = henka_transform_identity();
    henka_transform world_transform;
    henka_transform local_transform;

    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(
        world,
        (henka_vec3){0.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);

    parent = henka_scene_create_entity_named(scene, "Physics hierarchy parent");
    child = henka_scene_create_entity_named(scene, "Physics hierarchy child");
    HENKA_TEST_ASSERT(parent != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(child != HENKA_INVALID_ENTITY);

    parent_transform.position = (henka_vec3){10.0f, 0.0f, 0.0f};
    child_transform.position = (henka_vec3){2.0f, 0.0f, 0.0f};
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

    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_KINEMATIC,
        henka_physics_collider_sphere(0.5f),
        (henka_vec3){12.0f, 0.0f, 0.0f});
    desc.linked_scene = scene;
    desc.linked_entity = child;
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &body) == HENKA_SUCCESS);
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
    HENKA_TEST_ASSERT(henka_physics_body_sync_from_scene(
        world,
        body,
        false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(
        world,
        body,
        &body_state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(body_state.transform.position.x, 22.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(body_state.initial_transform.position.x, 12.0f, 0.0001f);
    HENKA_TEST_ASSERT(henka_physics_body_set_linear_velocity(
        world,
        body,
        (henka_vec3){3.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_sync_from_scene(
        world,
        body,
        false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(
        world,
        body,
        &body_state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(body_state.linear_velocity.x, 3.0f, 0.0001f);
    HENKA_TEST_ASSERT(henka_physics_body_sync_from_scene(
        world,
        body,
        true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(
        world,
        body,
        &body_state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(body_state.linear_velocity.x, 0.0f, 0.0001f);

    parent_transform.position.x = 10.0f;
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(
        scene,
        parent,
        parent_transform) == HENKA_SUCCESS);

    world_transform = desc.transform;
    world_transform.position.x = 14.0f;
    HENKA_TEST_ASSERT(henka_physics_body_set_transform(
        world,
        body,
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

    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(
        world,
        body,
        &body_state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_world_transform(
        scene,
        child,
        &world_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_local_transform(
        scene,
        child,
        &local_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        body_state.transform.position.x,
        world_transform.position.x,
        0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(world_transform.position.x, 14.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(local_transform.position.x, 4.0f, 0.0001f);

    henka_physics_world_destroy(world);
    henka_scene_destroy(scene);
}

static void henka_test_physics_editor_box_checkpoint_transaction(void)
{
    const size_t baseline=henka_memory_get_allocation_count();
    henka_physics_world* world=NULL;
    henka_scene *scene=NULL,*prepared=NULL;
    HENKA_TEST_ASSERT(henka_physics_world_create(&world)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene)==HENKA_SUCCESS);
    henka_physics_editor_box_checkpoint entries[2]={0};
    henka_physics_body_state old[2],current,unrelated_before,unrelated_after;
    for (size_t i=0;i<2U;++i)
    {
        entries[i].entity=henka_scene_create_entity_named(scene,"Native editor fixture");
        HENKA_TEST_ASSERT(entries[i].entity!=HENKA_INVALID_ENTITY);
        henka_physics_body_desc body=henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC,
            henka_physics_collider_box((henka_vec3){1,1,1}),(henka_vec3){(float)i*10.0f,0,0});
        body.linked_scene=scene;body.linked_entity=entries[i].entity;
        HENKA_TEST_ASSERT(henka_scene_set_entity_transform(scene,entries[i].entity,body.transform)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_scene_set_entity_local_bounds(scene,entries[i].entity,(henka_bounds){{0,0,0},{1,1,1}})==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_body_create(world,&body,&entries[i].body)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_body_get_state(world,entries[i].body,&old[i])==HENKA_SUCCESS);
    }
    henka_physics_body_id unrelated=HENKA_INVALID_PHYSICS_BODY_ID;
    henka_physics_body_desc terrain=henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC,
        henka_physics_collider_box((henka_vec3){20,1,20}),(henka_vec3){0,-50,0});
    const henka_entity other=henka_scene_create_entity_named(scene,"Unrelated linked body");
    HENKA_TEST_ASSERT(other!=HENKA_INVALID_ENTITY);
    terrain.linked_scene=scene;terrain.linked_entity=other;
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(scene,other,terrain.transform)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_create(world,&terrain,&unrelated)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world,unrelated,&unrelated_before)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_clone(scene,&prepared)==HENKA_SUCCESS);
    for (size_t i=0;i<2U;++i)
    {
        entries[i].transform=old[i].transform;
        entries[i].transform.position.y=3.0f+(float)i;
        entries[i].bounds=(henka_bounds){{0,0.5f,0},{2,3,4}};
        HENKA_TEST_ASSERT(henka_scene_set_entity_transform(prepared,entries[i].entity,entries[i].transform)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_scene_set_entity_local_bounds(prepared,entries[i].entity,entries[i].bounds)==HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(henka_physics_world_validate_editor_box_checkpoints(world,scene,prepared,entries,2)==HENKA_SUCCESS);
    henka_transform unrelated_changed=terrain.transform;unrelated_changed.position.y+=2.0f;
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(prepared,other,unrelated_changed)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_validate_editor_box_checkpoints(world,scene,prepared,entries,2)!=HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_set_entity_transform(prepared,other,terrain.transform)==HENKA_SUCCESS);

    henka_physics_editor_box_checkpoint duplicate[2]={entries[0],entries[0]};
    HENKA_TEST_ASSERT(henka_physics_world_validate_editor_box_checkpoints(world,scene,prepared,duplicate,2)!=HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_set_type(world,entries[1].body,HENKA_PHYSICS_BODY_DYNAMIC)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_validate_editor_box_checkpoints(world,scene,prepared,entries,2)!=HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_set_type(world,entries[1].body,HENKA_PHYSICS_BODY_STATIC)==HENKA_SUCCESS);

    HENKA_TEST_ASSERT(henka_physics_world_apply_editor_box_checkpoints(world,scene,entries,2)!=HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_replace_contents(scene,prepared)==HENKA_SUCCESS);
    henka_physics_editor_box_checkpoint invalid[2]={entries[0],entries[1]};
    invalid[1].bounds.extents.x=5.0f;
    HENKA_TEST_ASSERT(henka_physics_world_apply_editor_box_checkpoints(world,scene,invalid,2)!=HENKA_SUCCESS);
    for (size_t i=0;i<2U;++i)
    {
        HENKA_TEST_ASSERT(henka_physics_body_get_state(world,entries[i].body,&current)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(current.transform.position.y==old[i].transform.position.y && current.collider.data.box.half_extents.x==1.0f);
    }
    henka_memory_test_fail_after(0U);
    const henka_result applied=henka_physics_world_apply_editor_box_checkpoints(world,scene,entries,2);
    henka_memory_test_disable_failures();
    HENKA_TEST_ASSERT(applied==HENKA_SUCCESS);
    for (size_t i=0;i<2U;++i)
    {
        HENKA_TEST_ASSERT(henka_physics_body_get_state(world,entries[i].body,&current)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(current.linked_scene==scene && current.linked_entity==entries[i].entity &&
            current.transform.position.y==entries[i].transform.position.y &&
            current.initial_transform.position.y==entries[i].transform.position.y &&
            current.collider.data.box.half_extents.x==2.0f && current.collider.offset.y==0.5f);
    }
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world,unrelated,&unrelated_after)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(unrelated_after.transform.position.y==unrelated_before.transform.position.y &&
        unrelated_after.collider.data.box.half_extents.x==unrelated_before.collider.data.box.half_extents.x);
    henka_physics_body_id moving=HENKA_INVALID_PHYSICS_BODY_ID;
    henka_physics_body_desc moving_desc=henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC,
        henka_physics_collider_sphere(0.5f),entries[0].transform.position);
    HENKA_TEST_ASSERT(henka_physics_body_create(world,&moving_desc,&moving)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world,entries[0].body,&current)==HENKA_SUCCESS && current.colliding);
    HENKA_TEST_ASSERT(henka_physics_world_apply_editor_box_checkpoints(world,scene,entries,2)!=HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world,entries[0].body,&current)==HENKA_SUCCESS && current.colliding);

    henka_scene_destroy(prepared);
    henka_physics_world_destroy(world);henka_scene_destroy(scene);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count()==baseline);
}

static void henka_test_physics_scene_link_transaction(void)
{
    henka_scene* scene = NULL;
    henka_physics_world* world = NULL;
    henka_entity entities[2];
    henka_physics_body_id bodies[2];
    henka_physics_body_id rejected_body;
    henka_physics_body_desc desc;
    henka_physics_body_state before_states[2];
    henka_physics_body_state after_states[2];
    henka_transform before_scene_transforms[2];
    henka_transform after_scene_transforms[2];
    henka_transform attempted_transform;
    size_t body_count_before;
    size_t index;

    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    for (index = 0U; index < 2U; ++index)
    {
        entities[index] = henka_scene_create_entity_named(
            scene,
            index == 0U ? "Physics Transaction A" : "Physics Transaction B");
        HENKA_TEST_ASSERT(entities[index] != HENKA_INVALID_ENTITY);
    }
    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(
        world,
        (henka_vec3){0.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);

    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_DYNAMIC,
        henka_physics_collider_sphere(0.5f),
        (henka_vec3){0.0f, 1.0f, 0.0f});
    desc.linked_scene = scene;
    desc.linked_entity = entities[0];
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &bodies[0]) == HENKA_SUCCESS);
    desc.transform.position = (henka_vec3){2.0f, 1.0f, 0.0f};
    desc.linked_entity = entities[1];
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &bodies[1]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_set_linear_velocity(
        world,
        bodies[0],
        (henka_vec3){1.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_set_linear_velocity(
        world,
        bodies[1],
        (henka_vec3){-1.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);

    for (index = 0U; index < 2U; ++index)
    {
        HENKA_TEST_ASSERT(henka_physics_body_get_state(
            world,
            bodies[index],
            &before_states[index]) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_scene_get_entity_transform(
            scene,
            entities[index],
            &before_scene_transforms[index]) == HENKA_SUCCESS);
    }

    scene->render_revision = UINT64_MAX - UINT64_C(1);
    scene->content_revision = UINT64_MAX - UINT64_C(1);
    HENKA_TEST_ASSERT(henka_scene_has_render_revision_capacity(scene, 1U));
    HENKA_TEST_ASSERT(!henka_scene_has_render_revision_capacity(scene, 2U));
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_ERROR_LIMIT);
    HENKA_TEST_ASSERT(henka_scene_get_render_revision(scene) == UINT64_MAX - UINT64_C(1));
    HENKA_TEST_ASSERT(scene->content_revision == UINT64_MAX - UINT64_C(1));

    for (index = 0U; index < 2U; ++index)
    {
        HENKA_TEST_ASSERT(henka_physics_body_get_state(
            world,
            bodies[index],
            &after_states[index]) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_scene_get_entity_transform(
            scene,
            entities[index],
            &after_scene_transforms[index]) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(
            after_states[index].transform.position.x,
            before_states[index].transform.position.x,
            0.000001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(
            after_scene_transforms[index].position.x,
            before_scene_transforms[index].position.x,
            0.000001f);
    }
    HENKA_TEST_ASSERT(henka_physics_world_get_body_count(world) == 2U);

    scene->render_revision = UINT64_MAX;
    scene->content_revision = UINT64_MAX;
    attempted_transform = before_states[0].transform;
    attempted_transform.position.x += 4.0f;
    HENKA_TEST_ASSERT(henka_physics_body_set_transform(
        world,
        bodies[0],
        attempted_transform,
        true) == HENKA_ERROR_LIMIT);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(
        world,
        bodies[0],
        &after_states[0]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        after_states[0].transform.position.x,
        before_states[0].transform.position.x,
        0.000001f);
    rejected_body = HENKA_INVALID_PHYSICS_BODY_ID;
    body_count_before = henka_physics_world_get_body_count(world);
    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_DYNAMIC,
        henka_physics_collider_sphere(0.5f),
        (henka_vec3){50.0f, 1.0f, 0.0f});
    desc.linked_scene = scene;
    desc.linked_entity = entities[0];
    HENKA_TEST_ASSERT(henka_physics_body_create(
        world,
        &desc,
        &rejected_body) == HENKA_ERROR_LIMIT);
    HENKA_TEST_ASSERT(rejected_body == HENKA_INVALID_PHYSICS_BODY_ID);
    HENKA_TEST_ASSERT(henka_physics_world_get_body_count(world) == body_count_before);

    scene->render_revision = 100U;
    scene->content_revision = 100U;
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    for (index = 0U; index < 2U; ++index)
    {
        HENKA_TEST_ASSERT(henka_physics_body_get_state(
            world,
            bodies[index],
            &after_states[index]) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_scene_get_entity_transform(
            scene,
            entities[index],
            &after_scene_transforms[index]) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(after_states[index].transform.position.x !=
            before_states[index].transform.position.x);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(
            after_scene_transforms[index].position.x,
            after_states[index].transform.position.x,
            0.000001f);
    }

    scene->render_revision = UINT64_MAX;
    scene->content_revision = UINT64_MAX;
    HENKA_TEST_ASSERT(henka_physics_world_reset(world) == HENKA_ERROR_LIMIT);
    for (index = 0U; index < 2U; ++index)
    {
        henka_physics_body_state reset_state;
        henka_transform reset_scene_transform;

        HENKA_TEST_ASSERT(henka_physics_body_get_state(
            world,
            bodies[index],
            &reset_state) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_scene_get_entity_transform(
            scene,
            entities[index],
            &reset_scene_transform) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(
            reset_state.transform.position.x,
            after_states[index].transform.position.x,
            0.000001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(
            reset_scene_transform.position.x,
            after_scene_transforms[index].position.x,
            0.000001f);
    }

    henka_physics_world_destroy(world);
    henka_scene_destroy(scene);
}

static void henka_test_physics_scene_link_survives_scene_destroy(void)
{
    henka_scene* scene = NULL;
    henka_entity entity;
    henka_physics_world* world = NULL;
    henka_physics_body_desc desc;
    henka_physics_body_id body = HENKA_INVALID_PHYSICS_BODY_ID;
    henka_physics_body_id candidate_body = HENKA_INVALID_PHYSICS_BODY_ID;
    henka_physics_body_state state;
    henka_transform transform;

    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Destroyed Scene Link");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(
        world,
        (henka_vec3){0.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);
    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_DYNAMIC,
        henka_physics_collider_sphere(0.5f),
        (henka_vec3){0.0f, 1.0f, 0.0f});
    desc.linked_scene = scene;
    desc.linked_entity = entity;
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &body) == HENKA_SUCCESS);

    henka_scene_destroy(scene);
    HENKA_TEST_ASSERT(!henka_scene_is_entity_valid(scene, entity));
    HENKA_TEST_ASSERT(henka_scene_get_entity_count(scene) == 0U);
    HENKA_TEST_ASSERT(henka_scene_get_render_revision(scene) == 0U);

    HENKA_TEST_ASSERT(henka_physics_body_sync_from_scene(
        world,
        body,
        true) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(
        world,
        body,
        &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.transform.position.y, 1.0f, 0.0001f);

    /* A retired scene cannot be attached to a newly created body. */
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &candidate_body) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(candidate_body == HENKA_INVALID_PHYSICS_BODY_ID);

    scene = NULL;

    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    transform = henka_transform_identity();
    transform.position = (henka_vec3){2.0f, 3.0f, 4.0f};
    HENKA_TEST_ASSERT(henka_physics_body_set_transform(
        world,
        body,
        transform,
        true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(
        world,
        body,
        &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(state.linked_scene == NULL);
    HENKA_TEST_ASSERT(state.linked_entity == HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_physics_body_destroy(world, body) == HENKA_SUCCESS);

    /* World destruction must release links for bodies not explicitly destroyed. */
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "World Destroy Scene Link");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    desc.linked_scene = scene;
    desc.linked_entity = entity;
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &body) == HENKA_SUCCESS);
    henka_scene_destroy(scene);
    henka_physics_world_destroy(world);
    scene = NULL;
    world = NULL;
}

static void henka_test_physics_validation_and_tracking(void)
{
    size_t allocations_before;
    size_t contact_count;
    size_t event_count;
    henka_physics_body_desc desc;
    henka_physics_body_id first;
    henka_physics_body_id second;
    henka_physics_body_state state;
    henka_physics_world* world;
    henka_transform invalid_transform;

    allocations_before = henka_memory_get_allocation_count();
    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);

    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_DYNAMIC,
        henka_physics_collider_sphere(1.0f),
        (henka_vec3){0.0f, 0.0f, 0.0f});
    desc.transform.scale.x = 0.0f;
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &first) == HENKA_ERROR_INVALID_ARGUMENT);

    desc.transform = henka_transform_identity();
    desc.collider.is_trigger = true;
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &first) == HENKA_SUCCESS);
    desc.transform.position.x = 0.5f;
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &second) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_get_contacts(world, &contact_count) != NULL && contact_count == 1U);
    HENKA_TEST_ASSERT(henka_physics_world_get_events(world, &event_count) != NULL && event_count == 1U);

    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, first, &state) == HENKA_SUCCESS);
    invalid_transform = state.transform;
    invalid_transform.scale.y = 0.001f;
    HENKA_TEST_ASSERT(henka_physics_body_set_transform(world, first, invalid_transform, true) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, first, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.transform.scale.y, 1.0f, 0.0001f);

    HENKA_TEST_ASSERT(henka_physics_body_destroy(world, second) == HENKA_SUCCESS);
    (void)henka_physics_world_get_contacts(world, &contact_count);
    (void)henka_physics_world_get_events(world, &event_count);
    HENKA_TEST_ASSERT(contact_count == 0U);
    HENKA_TEST_ASSERT(event_count == 2U);
    HENKA_TEST_ASSERT(henka_test_count_pair_events(
        world,
        HENKA_PHYSICS_EVENT_TRIGGER_EXIT,
        first,
        second) == 1U);

    henka_physics_world_destroy(world);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count() == allocations_before);
}

static void henka_test_physics_destroy_preserves_contact_continuity(void)
{
    henka_physics_body_desc desc;
    henka_physics_body_id first;
    henka_physics_body_id second;
    henka_physics_body_id destroyed;
    henka_physics_body_id fourth;
    henka_physics_body_id replacement;
    henka_physics_body_state state;
    henka_physics_world* world;
    size_t contact_count;
    size_t event_count;

    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(
        world,
        (henka_vec3){0.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);

    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_DYNAMIC,
        henka_physics_collider_sphere(1.0f),
        (henka_vec3){0.0f, 0.0f, 0.0f});
    desc.collider.is_trigger = true;
    HENKA_TEST_ASSERT(henka_physics_body_create(
        world,
        &desc,
        &first) == HENKA_SUCCESS);
    desc.transform.position.x = 0.5f;
    HENKA_TEST_ASSERT(henka_physics_body_create(
        world,
        &desc,
        &second) == HENKA_SUCCESS);
    desc.transform.position.x = 10.0f;
    HENKA_TEST_ASSERT(henka_physics_body_create(
        world,
        &desc,
        &destroyed) == HENKA_SUCCESS);
    desc.transform.position.x = 10.5f;
    HENKA_TEST_ASSERT(henka_physics_body_create(
        world,
        &desc,
        &fourth) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_count_pair_events(
        world,
        HENKA_PHYSICS_EVENT_TRIGGER_ENTER,
        first,
        second) == 1U);
    HENKA_TEST_ASSERT(henka_test_count_pair_events(
        world,
        HENKA_PHYSICS_EVENT_TRIGGER_ENTER,
        destroyed,
        fourth) == 1U);

    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_count_pair_events(
        world,
        HENKA_PHYSICS_EVENT_TRIGGER_STAY,
        first,
        second) == 1U);
    HENKA_TEST_ASSERT(henka_test_count_pair_events(
        world,
        HENKA_PHYSICS_EVENT_TRIGGER_STAY,
        destroyed,
        fourth) == 1U);

    HENKA_TEST_ASSERT(henka_physics_body_destroy(
        world,
        destroyed) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_get_contacts(
        world,
        &contact_count) != NULL);
    HENKA_TEST_ASSERT(contact_count == 1U);
    HENKA_TEST_ASSERT(henka_physics_world_get_events(
        world,
        &event_count) != NULL);
    HENKA_TEST_ASSERT(event_count == 3U);
    HENKA_TEST_ASSERT(henka_test_count_pair_events(
        world,
        HENKA_PHYSICS_EVENT_TRIGGER_STAY,
        first,
        second) == 1U);
    HENKA_TEST_ASSERT(henka_test_count_pair_events(
        world,
        HENKA_PHYSICS_EVENT_TRIGGER_STAY,
        destroyed,
        fourth) == 1U);
    HENKA_TEST_ASSERT(henka_test_count_pair_events(
        world,
        HENKA_PHYSICS_EVENT_TRIGGER_EXIT,
        destroyed,
        fourth) == 1U);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(
        world,
        first,
        &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(state.colliding);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(
        world,
        second,
        &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(state.colliding);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(
        world,
        fourth,
        &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!state.colliding && !state.grounded);

    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_get_events(
        world,
        &event_count) != NULL);
    HENKA_TEST_ASSERT(event_count == 1U);
    HENKA_TEST_ASSERT(henka_test_count_pair_events(
        world,
        HENKA_PHYSICS_EVENT_TRIGGER_STAY,
        first,
        second) == 1U);
    HENKA_TEST_ASSERT(!henka_test_has_event(
        world,
        HENKA_PHYSICS_EVENT_TRIGGER_ENTER));
    HENKA_TEST_ASSERT(!henka_test_has_event(
        world,
        HENKA_PHYSICS_EVENT_TRIGGER_EXIT));

    desc.transform.position.x = 20.0f;
    HENKA_TEST_ASSERT(henka_physics_body_create(
        world,
        &desc,
        &replacement) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(replacement != destroyed);
    HENKA_TEST_ASSERT(henka_physics_body_destroy(
        world,
        destroyed) == HENKA_ERROR_INVALID_ARGUMENT);

    henka_physics_world_destroy(world);
}

static void henka_test_physics_transactional_allocation_failure(void)
{
    static const size_t failure_points[] = {0U, 2U, 3U, 4U};
    size_t allocation_count;
    henka_test_physics_snapshot after_failure;
    henka_test_physics_snapshot before_failure;
    henka_physics_body_desc desc;
    henka_physics_body_id first;
    size_t failure_index;
    henka_physics_body_id second;
    henka_physics_body_state state_after;
    henka_physics_body_state state_before;
    henka_entity entity;
    henka_result result;
    henka_scene* scene;
    henka_physics_world* world;

    allocation_count = henka_memory_get_allocation_count();
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(
        scene,
        "Transactional Physics Body");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(
        world,
        (henka_vec3){0.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);

    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_KINEMATIC,
        henka_physics_collider_sphere(1.0f),
        (henka_vec3){0.0f, 0.0f, 0.0f});
    desc.collider.is_trigger = true;
    desc.linear_velocity.x = 1.0f;
    desc.linked_scene = scene;
    desc.linked_entity = entity;
    HENKA_TEST_ASSERT(henka_physics_body_create(
        world,
        &desc,
        &first) == HENKA_SUCCESS);
    desc.transform.position.x = 0.5f;
    desc.linear_velocity.x = 0.0f;
    desc.linked_scene = NULL;
    desc.linked_entity = HENKA_INVALID_ENTITY;
    HENKA_TEST_ASSERT(henka_physics_body_create(
        world,
        &desc,
        &second) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_capture_physics_snapshot(
        world,
        first,
        second,
        scene,
        entity,
        &before_failure));
    HENKA_TEST_ASSERT(before_failure.contact_count == 1U);
    HENKA_TEST_ASSERT(before_failure.current_pair_count == 1U);
    HENKA_TEST_ASSERT(before_failure.previous_pair_count == 1U);
    HENKA_TEST_ASSERT(before_failure.event_count == 1U);

    for (failure_index = 0U;
        failure_index < sizeof(failure_points) / sizeof(failure_points[0]);
        ++failure_index)
    {
        size_t allocations_before_failure;

        allocations_before_failure = henka_memory_get_allocation_count();
        henka_memory_test_fail_after(failure_points[failure_index]);
        result = henka_physics_world_step_fixed(world);
        henka_memory_test_disable_failures();
        HENKA_TEST_ASSERT(result == HENKA_ERROR_OUT_OF_MEMORY);
        HENKA_TEST_ASSERT(henka_test_capture_physics_snapshot(
            world,
            first,
            second,
            scene,
            entity,
            &after_failure));
        HENKA_TEST_ASSERT(henka_test_physics_snapshots_equal(
            &before_failure,
            &after_failure));
        HENKA_TEST_ASSERT(
            henka_memory_get_allocation_count() ==
            allocations_before_failure);
    }

    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_has_event(
        world,
        HENKA_PHYSICS_EVENT_TRIGGER_STAY));
    HENKA_TEST_ASSERT(henka_physics_body_get_state(
        world,
        first,
        &state_after) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(
        state_after.transform.position.x >
        before_failure.body_states[0].transform.position.x);
    HENKA_TEST_ASSERT(henka_scene_get_entity_transform(
        scene,
        entity,
        &after_failure.scene_transform) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        after_failure.scene_transform.position.x,
        state_after.transform.position.x,
        0.000001f);

    state_before = state_after;
    henka_memory_test_fail_after(8U);
    result = henka_physics_world_step(
        world,
        henka_physics_world_get_fixed_timestep(world) * 2.0f);
    henka_memory_test_disable_failures();
    HENKA_TEST_ASSERT(result == HENKA_ERROR_OUT_OF_MEMORY);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(
        world,
        first,
        &state_after) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(state_after.transform.position.x >
        state_before.transform.position.x);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        state_after.transform.position.x,
        state_before.transform.position.x +
            state_before.linear_velocity.x *
                henka_physics_world_get_fixed_timestep(world),
        0.000001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        henka_physics_test_get_accumulator(world),
        henka_physics_world_get_fixed_timestep(world),
        0.000001f);
    HENKA_TEST_ASSERT(henka_test_has_event(
        world,
        HENKA_PHYSICS_EVENT_TRIGGER_STAY));

    state_before = state_after;
    HENKA_TEST_ASSERT(henka_physics_world_step(
        world,
        0.0f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(
        world,
        first,
        &state_after) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(state_after.transform.position.x >
        state_before.transform.position.x);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        henka_physics_test_get_accumulator(world),
        0.0f,
        0.000001f);

    henka_physics_world_destroy(world);
    henka_scene_destroy(scene);
    HENKA_TEST_ASSERT(
        henka_memory_get_allocation_count() == allocation_count);
}

static void henka_test_physics_capacity_growth(void)
{
    enum
    {
        BODY_COUNT = 20
    };
    henka_physics_body_id body;
    henka_physics_body_desc desc;
    const henka_physics_event* events;
    henka_physics_world* world;
    size_t contact_count;
    size_t event_count;
    int index;

    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(world, (henka_vec3){0.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);

    for (index = 0; index < BODY_COUNT; ++index)
    {
        desc = henka_test_physics_body(
            HENKA_PHYSICS_BODY_DYNAMIC,
            henka_physics_collider_sphere(1.0f),
            (henka_vec3){0.0f, 0.0f, 0.0f});
        desc.collider.is_trigger = true;
        HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &body) == HENKA_SUCCESS);
    }

    HENKA_TEST_ASSERT(henka_physics_world_get_body_count(world) == (size_t)BODY_COUNT);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_get_contacts(world, &contact_count) != NULL);
    HENKA_TEST_ASSERT(contact_count == ((size_t)BODY_COUNT * (BODY_COUNT - 1U)) / 2U);

    events = henka_physics_world_get_events(world, &event_count);
    HENKA_TEST_ASSERT(events != NULL);
    HENKA_TEST_ASSERT(event_count == contact_count);

    henka_physics_world_destroy(world);
}

static void henka_test_physics_numeric_failures(void)
{
    size_t allocation_count;
    henka_physics_body_desc desc;
    henka_physics_body_desc second_desc;
    henka_physics_body_id body;
    henka_physics_body_id first;
    henka_physics_body_id second;
    henka_physics_body_id hazard;
    henka_physics_body_state before;
    henka_physics_body_state after;
    henka_physics_body_state first_before;
    henka_physics_body_state second_before;
    henka_physics_body_state first_after;
    henka_physics_body_state second_after;
    henka_physics_event saved_event;
    henka_physics_event before_failure_event;
    const henka_physics_event* events;
    size_t event_count;
    size_t current_pair_count;
    size_t previous_pair_count;
    henka_scene* scene;
    henka_entity entity;
    henka_transform scene_before;
    henka_transform scene_after;
    henka_physics_world* world;
    henka_result result;
    int recovery_index;

    allocation_count = henka_memory_get_allocation_count();

    /* A representable near-limit kinematic move remains supported. */
    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_fixed_timestep(world, 0.5f) == HENKA_SUCCESS);
    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_KINEMATIC,
        henka_physics_collider_sphere(0.5f),
        (henka_vec3){0.0f, 0.0f, 0.0f});
    desc.linear_velocity.x = FLT_MAX * 0.25f;
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &body) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, body, &after) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_physics_float_is_finite(after.transform.position.x));
    HENKA_TEST_ASSERT(after.transform.position.x > 0.0f);
    henka_physics_world_destroy(world);

    /* Position overflow rolls back the body, scene link, and accumulator. */
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    entity = henka_scene_create_entity_named(scene, "Numeric Physics Body");
    HENKA_TEST_ASSERT(entity != HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_fixed_timestep(world, 0.25f) == HENKA_SUCCESS);
    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_KINEMATIC,
        henka_physics_collider_sphere(0.5f),
        (henka_vec3){FLT_MAX * 0.8f, 20.0f, 0.0f});
    desc.linear_velocity.x = FLT_MAX;
    desc.linked_scene = scene;
    desc.linked_entity = entity;
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &body) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, body, &before) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_transform(scene, entity, &scene_before) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_physics_test_get_accumulator(world), 0.0f, 0.0f);
    result = henka_physics_world_step(world, 0.25f);
    HENKA_TEST_ASSERT(result == HENKA_ERROR_NUMERIC_RANGE);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, body, &after) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(memcmp(&before, &after, sizeof(before)) == 0);
    HENKA_TEST_ASSERT(henka_scene_get_entity_transform(scene, entity, &scene_after) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(memcmp(&scene_before, &scene_after, sizeof(scene_before)) == 0);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_physics_test_get_accumulator(world), 0.0f, 0.0f);
    HENKA_TEST_ASSERT(henka_physics_body_set_linear_velocity(
        world,
        body,
        (henka_vec3){0.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    henka_physics_world_destroy(world);
    henka_scene_destroy(scene);

    /* Gravity can overflow an otherwise finite velocity update. */
    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_fixed_timestep(world, 1.0f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(
        world,
        (henka_vec3){FLT_MAX, 0.0f, 0.0f}) == HENKA_SUCCESS);
    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_DYNAMIC,
        henka_physics_collider_sphere(0.5f),
        (henka_vec3){0.0f, 30.0f, 0.0f});
    desc.linear_velocity.x = FLT_MAX;
    desc.material.linear_damping = 0.0f;
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &body) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, body, &before) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_ERROR_NUMERIC_RANGE);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, body, &after) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(memcmp(&before, &after, sizeof(before)) == 0);
    henka_physics_world_destroy(world);

    /* A finite angular vector whose magnitude exceeds float range is rejected. */
    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_fixed_timestep(world, 1.0f) == HENKA_SUCCESS);
    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_KINEMATIC,
        henka_physics_collider_sphere(0.5f),
        (henka_vec3){0.0f, 40.0f, 0.0f});
    desc.angular_velocity = (henka_vec3){FLT_MAX, FLT_MAX, 0.0f};
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &body) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, body, &before) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_ERROR_NUMERIC_RANGE);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, body, &after) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(memcmp(&before, &after, sizeof(before)) == 0);
    henka_physics_world_destroy(world);

    /* Opposing near-limit velocities overflow response-relative velocity. */
    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(
        world,
        (henka_vec3){0.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_fixed_timestep(
        world,
        nextafterf(0.0f, 1.0f)) == HENKA_SUCCESS);
    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_DYNAMIC,
        henka_physics_collider_sphere(10.0f),
        (henka_vec3){0.0f, 0.0f, 0.0f});
    desc.material.linear_damping = 0.0f;
    desc.linear_velocity.x = FLT_MAX;
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &first) == HENKA_SUCCESS);
    desc.linear_velocity.x = -FLT_MAX;
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &second) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, first, &first_before) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, second, &second_before) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_ERROR_NUMERIC_RANGE);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, first, &first_after) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, second, &second_after) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(memcmp(&first_before, &first_after, sizeof(first_before)) == 0);
    HENKA_TEST_ASSERT(memcmp(&second_before, &second_after, sizeof(second_before)) == 0);
    henka_physics_world_destroy(world);

    /* A finite correction that would make collider bounds unrepresentable rolls back. */
    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(
        world,
        (henka_vec3){0.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);
    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_DYNAMIC,
        henka_physics_collider_sphere(FLT_MAX * 0.1f),
        (henka_vec3){FLT_MAX * 0.8f, 0.0f, 0.0f});
    desc.material.linear_damping = 0.0f;
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &first) == HENKA_SUCCESS);
    second_desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_STATIC,
        henka_physics_collider_sphere(FLT_MAX * 0.1f),
        (henka_vec3){FLT_MAX * 0.75f, 0.0f, 0.0f});
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &second_desc, &second) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, first, &first_before) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, second, &second_before) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_ERROR_NUMERIC_RANGE);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, first, &first_after) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, second, &second_after) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(memcmp(&first_before, &first_after, sizeof(first_before)) == 0);
    HENKA_TEST_ASSERT(memcmp(&second_before, &second_after, sizeof(second_before)) == 0);
    henka_physics_world_destroy(world);

    /* Numeric failure elsewhere preserves an unrelated STAY pair and recovers repeatedly. */
    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(
        world,
        (henka_vec3){0.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_fixed_timestep(world, 1.0f) == HENKA_SUCCESS);
    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_KINEMATIC,
        henka_physics_collider_sphere(1.0f),
        (henka_vec3){0.0f, 0.0f, 0.0f});
    desc.collider.is_trigger = true;
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &first) == HENKA_SUCCESS);
    second_desc = desc;
    second_desc.type = HENKA_PHYSICS_BODY_STATIC;
    second_desc.transform.position.x = 0.5f;
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &second_desc, &second) == HENKA_SUCCESS);
    desc.collider.is_trigger = false;
    desc.transform.position = (henka_vec3){FLT_MAX * 0.5f, 50.0f, 0.0f};
    desc.linear_velocity.x = FLT_MAX;
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &hazard) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_set_linear_velocity(
        world,
        hazard,
        (henka_vec3){0.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_count_pair_events(
        world,
        HENKA_PHYSICS_EVENT_TRIGGER_STAY,
        first,
        second) == 1U);
    events = henka_physics_world_get_events(world, &event_count);
    HENKA_TEST_ASSERT(events != NULL && event_count == 1U);
    /* Snapshot the complete object representation, including C padding. */
    memcpy(&saved_event, &events[0], sizeof(saved_event));
    current_pair_count = henka_physics_test_get_current_pair_count(world);
    previous_pair_count = henka_physics_test_get_previous_pair_count(world);
    for (recovery_index = 0; recovery_index < 3; ++recovery_index)
    {
        events = henka_physics_world_get_events(world, &event_count);
        HENKA_TEST_ASSERT(events != NULL && event_count == 1U);
        /* A successful step may regenerate unspecified C padding. Require
         * every public value to stay identical across successful recovery,
         * and every object byte to stay identical across a failed step. */
        HENKA_TEST_ASSERT(events[0].type == saved_event.type &&
            events[0].contact.body_a == saved_event.contact.body_a &&
            events[0].contact.body_b == saved_event.contact.body_b &&
            events[0].contact.normal.x == saved_event.contact.normal.x &&
            events[0].contact.normal.y == saved_event.contact.normal.y &&
            events[0].contact.normal.z == saved_event.contact.normal.z &&
            events[0].contact.point.x == saved_event.contact.point.x &&
            events[0].contact.point.y == saved_event.contact.point.y &&
            events[0].contact.point.z == saved_event.contact.point.z &&
            events[0].contact.penetration == saved_event.contact.penetration &&
            events[0].contact.is_trigger == saved_event.contact.is_trigger);
        memcpy(&before_failure_event, &events[0], sizeof(before_failure_event));
        HENKA_TEST_ASSERT(henka_physics_body_set_linear_velocity(
            world,
            hazard,
            (henka_vec3){FLT_MAX, 0.0f, 0.0f}) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_ERROR_NUMERIC_RANGE);
        events = henka_physics_world_get_events(world, &event_count);
        HENKA_TEST_ASSERT(events != NULL && event_count == 1U);
        HENKA_TEST_ASSERT(memcmp(&before_failure_event, &events[0], sizeof(before_failure_event)) == 0);
        HENKA_TEST_ASSERT(henka_physics_test_get_current_pair_count(world) == current_pair_count);
        HENKA_TEST_ASSERT(henka_physics_test_get_previous_pair_count(world) == previous_pair_count);
        HENKA_TEST_ASSERT(henka_physics_body_set_linear_velocity(
            world,
            hazard,
            (henka_vec3){0.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_test_count_pair_events(
            world,
            HENKA_PHYSICS_EVENT_TRIGGER_STAY,
            first,
            second) == 1U);
    }
    henka_memory_test_fail_after(0U);
    result = henka_physics_world_step_fixed(world);
    henka_memory_test_disable_failures();
    HENKA_TEST_ASSERT(result == HENKA_ERROR_OUT_OF_MEMORY);
    henka_physics_world_destroy(world);

    HENKA_TEST_ASSERT(henka_memory_get_allocation_count() == allocation_count);
}

static void henka_test_physics_query_and_accumulator_hardening(void)
{
    henka_physics_world* world;
    henka_physics_body_desc desc;
    henka_physics_body_id body;
    henka_physics_body_id box;
    henka_physics_body_id plane;
    henka_physics_body_state state;
    henka_physics_debug_shape debug_shape;
    henka_physics_raycast_hit hit;
    float position_after_capped_step;

    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(
        world,
        (henka_vec3){0.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);

    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_STATIC,
        henka_physics_collider_box((henka_vec3){1.0f, 1.0f, 1.0f}),
        (henka_vec3){0.0f, 0.0f, 0.0f});
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &box) == HENKA_SUCCESS);

    hit = (henka_physics_raycast_hit){
        true,
        box,
        {3.0f, 3.0f, 3.0f},
        {4.0f, 4.0f, 4.0f},
        5.0f};
    HENKA_TEST_ASSERT(henka_physics_world_raycast(
        world,
        (henka_ray){{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}},
        10.0f,
        HENKA_PHYSICS_ALL_LAYERS,
        &hit) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(!hit.hit);
    HENKA_TEST_ASSERT(hit.body == HENKA_INVALID_PHYSICS_BODY_ID);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(hit.distance, 0.0f, 0.0f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(hit.normal.x, 0.0f, 0.0f);

    HENKA_TEST_ASSERT(henka_physics_world_raycast(
        world,
        (henka_ray){{0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}},
        10.0f,
        HENKA_PHYSICS_ALL_LAYERS,
        &hit) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(hit.hit && hit.body == box);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(hit.distance, 1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(hit.normal.x, 1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(hit.normal.y, 0.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(hit.normal.z, 0.0f, 0.0001f);

    /* A ray direction describes orientation, not its travel distance. */
    HENKA_TEST_ASSERT(henka_physics_world_raycast(
        world,
        (henka_ray){{0.0f, 0.0f, 0.0f}, {FLT_MIN, 0.0f, 0.0f}},
        10.0f,
        HENKA_PHYSICS_ALL_LAYERS,
        &hit) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(hit.hit && hit.body == box);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(hit.distance, 1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(hit.normal.x, 1.0f, 0.0001f);

    HENKA_TEST_ASSERT(henka_physics_world_raycast(
        world,
        (henka_ray){{0.0f, 0.0f, 0.0f}, {FLT_MAX, FLT_MAX, 0.0f}},
        10.0f,
        HENKA_PHYSICS_ALL_LAYERS,
        &hit) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(hit.hit && hit.body == box);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(hit.distance, 1.4142135f, 0.0002f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(hit.normal.x, 1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(hit.normal.y, 0.0f, 0.0001f);

    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_STATIC,
        henka_physics_collider_plane((henka_vec3){0.0f, 1.0f, 0.0f}, 0.0f),
        (henka_vec3){0.0f, 0.0f, 0.0f});
    desc.collider.offset.y = 2.0f;
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &plane) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_raycast(
        world,
        (henka_ray){{3.0f, 5.0f, 0.0f}, {0.0f, -1.0f, 0.0f}},
        10.0f,
        HENKA_PHYSICS_ALL_LAYERS,
        &hit) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(hit.hit && hit.body == plane);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(hit.distance, 3.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(hit.point.y, 2.0f, 0.0001f);

    HENKA_TEST_ASSERT(henka_physics_body_destroy(world, plane) == HENKA_SUCCESS);
    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_STATIC,
        henka_physics_collider_plane((henka_vec3){0.0f, 1.0f, 0.0f}, 0.0f),
        (henka_vec3){4.0f, 4.0f, 0.0f});
    desc.transform.rotation = henka_quat_from_axis_angle(
        (henka_vec3){0.0f, 0.0f, 1.0f},
        -90.0f * HENKA_DEG_TO_RAD);
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &plane) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_raycast(
        world,
        (henka_ray){{8.0f, 4.0f, 0.0f}, {-1.0f, 0.0f, 0.0f}},
        10.0f,
        HENKA_PHYSICS_ALL_LAYERS,
        &hit) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(hit.hit && hit.body == plane);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(hit.distance, 4.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(hit.point.x, 4.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(hit.normal.x, 1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(hit.normal.y, 0.0f, 0.0001f);

    debug_shape.body = box;
    debug_shape.colliding = true;
    debug_shape.grounded = true;
    HENKA_TEST_ASSERT(henka_physics_world_get_debug_shape(
        world,
        99U,
        &debug_shape) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(debug_shape.body == HENKA_INVALID_PHYSICS_BODY_ID);
    HENKA_TEST_ASSERT(!debug_shape.colliding && !debug_shape.grounded);

    state.id = box;
    state.linked_scene = (henka_scene*)world;
    state.linked_entity = 99U;
    HENKA_TEST_ASSERT(henka_physics_body_get_state(
        world,
        HENKA_INVALID_PHYSICS_BODY_ID,
        &state) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(state.id == HENKA_INVALID_PHYSICS_BODY_ID);
    HENKA_TEST_ASSERT(state.linked_scene == NULL);
    HENKA_TEST_ASSERT(state.linked_entity == HENKA_INVALID_ENTITY);

    body = 77U;
    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_DYNAMIC,
        henka_physics_collider_sphere(0.5f),
        (henka_vec3){6.0f, 0.0f, 0.0f});
    desc.mass = nextafterf(0.0f, 1.0f);
    HENKA_TEST_ASSERT(henka_physics_body_create(
        world,
        &desc,
        &body) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(body == HENKA_INVALID_PHYSICS_BODY_ID);

    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_STATIC,
        henka_physics_collider_box((henka_vec3){2.0f, 1.0f, 1.0f}),
        (henka_vec3){0.0f, 0.0f, 0.0f});
    desc.transform.scale.x = FLT_MAX;
    HENKA_TEST_ASSERT(henka_physics_body_create(
        world,
        &desc,
        &body) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(body == HENKA_INVALID_PHYSICS_BODY_ID);

    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, box, &state) == HENKA_SUCCESS);
    state.transform.position.x = FLT_MAX;
    state.transform.scale.x = FLT_MAX;
    HENKA_TEST_ASSERT(henka_physics_body_set_transform(
        world,
        box,
        state.transform,
        true) == HENKA_ERROR_INVALID_ARGUMENT);
    desc.collider = henka_physics_collider_box(
        (henka_vec3){FLT_MAX, 1.0f, 1.0f});
    desc.collider.offset.x = FLT_MAX;
    HENKA_TEST_ASSERT(henka_physics_body_set_collider(
        world,
        box,
        desc.collider) == HENKA_ERROR_INVALID_ARGUMENT);

    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_STATIC,
        henka_physics_collider_plane(
            (henka_vec3){FLT_MAX, FLT_MAX, 0.0f},
            0.0f),
        (henka_vec3){0.0f, 0.0f, 0.0f});
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &plane) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_raycast(
        world,
        (henka_ray){{3.0f, 3.0f, 3.0f}, {-1.0f, -1.0f, 0.0f}},
        10.0f,
        HENKA_PHYSICS_ALL_LAYERS,
        &hit) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(hit.hit && hit.body == plane);
    HENKA_TEST_ASSERT(henka_test_physics_float_is_finite(hit.normal.x));
    HENKA_TEST_ASSERT(henka_test_physics_float_is_finite(hit.normal.y));
    henka_physics_world_destroy(world);

    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(
        world,
        (henka_vec3){0.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_fixed_timestep(world, 0.001f) == HENKA_SUCCESS);
    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_KINEMATIC,
        henka_physics_collider_box((henka_vec3){0.5f, 0.5f, 0.5f}),
        (henka_vec3){0.0f, 5.0f, 0.0f});
    desc.linear_velocity.x = 1.0f;
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &body) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step(world, 0.25f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, body, &state) == HENKA_SUCCESS);
    position_after_capped_step = state.transform.position.x;
    HENKA_TEST_ASSERT(position_after_capped_step > 0.015f);
    HENKA_TEST_ASSERT(position_after_capped_step < 0.017f);
    HENKA_TEST_ASSERT(henka_physics_world_step(world, 0.0f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, body, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        state.transform.position.x,
        position_after_capped_step,
        0.000001f);
    henka_physics_world_destroy(world);

    HENKA_TEST_ASSERT(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(
        world,
        (henka_vec3){0.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);
    desc = henka_test_physics_body(
        HENKA_PHYSICS_BODY_DYNAMIC,
        henka_physics_collider_sphere(0.5f),
        (henka_vec3){0.0f, 0.0f, 0.0f});
    HENKA_TEST_ASSERT(henka_physics_body_create(world, &desc, &body) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_set_linear_velocity(
        world,
        body,
        (henka_vec3){FLT_MAX, 0.0f, 0.0f}) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_apply_impulse(
        world,
        body,
        (henka_vec3){FLT_MAX, 0.0f, 0.0f}) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(world, body, &state) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(state.linear_velocity.x == FLT_MAX);
    henka_physics_world_destroy(world);
}
static void henka_test_physics_continuous_primitives(void)
{
    const henka_physics_collider_desc shapes[]={
        henka_physics_collider_sphere(0.25f),
        henka_physics_collider_capsule(0.25f,0.5f),
        henka_physics_collider_box((henka_vec3){0.25f,0.5f,0.25f})};
    for (size_t shape=0;shape<sizeof(shapes)/sizeof(shapes[0]);++shape)
    {
        henka_physics_world* w=NULL;
        henka_physics_body_id body,wall,trigger,hidden;
        henka_physics_body_state state;
        HENKA_TEST_ASSERT(henka_physics_world_create(&w)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(!henka_physics_world_get_continuous_collision(w));
        HENKA_TEST_ASSERT(henka_physics_world_set_continuous_collision(w,true)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_set_gravity(w,(henka_vec3){0,0,0})==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_set_fixed_timestep(w,0.1f)==HENKA_SUCCESS);
        henka_physics_body_desc desc=henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC,shapes[shape],(henka_vec3){-5,0,0});
        desc.linear_velocity=(henka_vec3){100,0,0};
        desc.material=(henka_physics_material){0,0,0,0,0};
        HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&body)==HENKA_SUCCESS);
        desc=henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC,
            henka_physics_collider_box((henka_vec3){0.01f,3,3}),(henka_vec3){0,0,0});
        desc.material=(henka_physics_material){0,0,0,0,0};
        HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&wall)==HENKA_SUCCESS);
        desc.collider.is_trigger=true;desc.transform.position.x=-2;
        HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&trigger)==HENKA_SUCCESS);
        desc.transform.position.x=2;
        HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&hidden)==HENKA_SUCCESS);
        henka_physics_sweep_hit hit;
        HENKA_TEST_ASSERT(henka_physics_world_sweep_body(w,body,(henka_vec3){10,0,0},false,&hit)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(hit.hit && hit.body==wall && fabs(hit.fraction-0.474)<1e-6 && hit.normal.x<-0.99f);
        HENKA_TEST_ASSERT(henka_physics_world_sweep_body(w,body,(henka_vec3){10,0,0},true,&hit)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(hit.hit && hit.body==trigger && fabs(hit.fraction-0.274)<1e-6);
        HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_body_get_state(w,body,&state)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(state.transform.position.x,-0.26f,0.00002f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(state.linear_velocity.x,0,0.00001f);
        HENKA_TEST_ASSERT(henka_test_count_pair_events(w,HENKA_PHYSICS_EVENT_COLLISION_ENTER,body,wall)==1);
        HENKA_TEST_ASSERT(henka_test_count_pair_events(w,HENKA_PHYSICS_EVENT_TRIGGER_ENTER,body,trigger)==1);
        HENKA_TEST_ASSERT(henka_test_count_pair_events(w,HENKA_PHYSICS_EVENT_TRIGGER_ENTER,body,hidden)==0);
        HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_test_count_pair_events(w,HENKA_PHYSICS_EVENT_TRIGGER_EXIT,body,trigger)==1);
        HENKA_TEST_ASSERT(henka_test_count_pair_events(w,HENKA_PHYSICS_EVENT_COLLISION_STAY,body,wall)==1);
        HENKA_TEST_ASSERT(henka_physics_body_sweep_against(w,body,wall,(henka_vec3){-1,0,0},false,&hit)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(!hit.hit || (hit.fraction==0 && hit.penetration<0.00002f));
        henka_physics_world_destroy(w);
    }
}

static void henka_test_physics_continuous_relative_motion(void)
{
    henka_physics_world* w=NULL;
    henka_physics_body_id a,b;
    henka_physics_body_state sa,sb;
    HENKA_TEST_ASSERT(henka_physics_world_create(&w)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(w,(henka_vec3){0,0,0})==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_fixed_timestep(w,0.1f)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_continuous_collision(w,true)==HENKA_SUCCESS);
    henka_physics_body_desc desc=henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC,
        henka_physics_collider_sphere(0.5f),(henka_vec3){-5,0,0});
    desc.material=(henka_physics_material){1,0,0,0,0};
    desc.linear_velocity=(henka_vec3){100,0,0};
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&a)==HENKA_SUCCESS);
    desc.transform.position.x=5;desc.linear_velocity.x=-100;
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&b)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(w,a,&sa)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(w,b,&sb)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(sa.transform.position.x,-6,0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(sb.transform.position.x,6,0.0001f);
    HENKA_TEST_ASSERT(sa.linear_velocity.x==-100 && sb.linear_velocity.x==100);
    HENKA_TEST_ASSERT(henka_test_count_pair_events(w,HENKA_PHYSICS_EVENT_COLLISION_ENTER,a,b)==1);
    size_t count;
    (void)henka_physics_world_get_contacts(w,&count);
    HENKA_TEST_ASSERT(count==0);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_count_pair_events(w,HENKA_PHYSICS_EVENT_COLLISION_EXIT,a,b)==1);
    henka_physics_world_destroy(w);
}

#define HENKA_TEST_PHYSICS_ASSERT_CLEANUP(condition) \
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

static void henka_test_physics_traversal_snap_publishes_support_contact(void)
{
    henka_physics_world* world = NULL;
    henka_physics_body_id ground = HENKA_INVALID_PHYSICS_BODY_ID;
    henka_physics_body_id character = HENKA_INVALID_PHYSICS_BODY_ID;
    henka_physics_body_state state;
    henka_physics_body_desc desc;
    const henka_physics_contact* contacts;
    size_t contact_count = 0U;

    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(henka_physics_world_set_gravity(
        world, (henka_vec3){0.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);
    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(henka_physics_world_set_continuous_collision(
        world, true) == HENKA_SUCCESS);
    desc = henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC,
        henka_physics_collider_box((henka_vec3){20.0f, 0.5f, 20.0f}),
        (henka_vec3){0.0f, -0.5f, 0.0f});
    desc.material = (henka_physics_material){0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(henka_physics_body_create(
        world, &desc, &ground) == HENKA_SUCCESS);
    desc = henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC,
        henka_physics_collider_capsule(0.45f, 0.5f),
        (henka_vec3){0.0f, 1.15f, 0.0f});
    desc.material = (henka_physics_material){0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(henka_physics_body_create(
        world, &desc, &character) == HENKA_SUCCESS);

    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(henka_physics_prepare_character_motion(
        world, character, (henka_vec3){0.0f, 0.0f, 0.0f},
        (henka_physics_traversal_request){
            .active = true, .step_height = 0.0f, .snap_distance = 0.3f,
            .slope_cosine = 0.70710677f, .drive = {0.0f, 0.0f, 0.0f},
            .carry_x = 0.0f, .carry_z = 0.0f}) == HENKA_SUCCESS);
    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(henka_physics_body_get_state(
        world, character, &state) == HENKA_SUCCESS);
    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(state.transform.position.y < 1.0f);
    contacts = henka_physics_world_get_contacts(world, &contact_count);
    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(contacts != NULL && contact_count == 1U);
    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(contacts[0].body_a == ground &&
        contacts[0].body_b == character && contacts[0].normal.y > 0.99f);
    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(state.grounded);

cleanup:
    if (world != NULL) henka_physics_world_destroy(world);
}

static void henka_test_physics_traversal_support_does_not_rebound_case(
    bool enable_global_contacts,bool traversal_created_first)
{
    henka_physics_world* world = NULL;
    henka_physics_body_id ground = HENKA_INVALID_PHYSICS_BODY_ID;
    henka_physics_body_id character = HENKA_INVALID_PHYSICS_BODY_ID;
    henka_physics_body_id remote_obb = HENKA_INVALID_PHYSICS_BODY_ID;
    henka_physics_body_state state;
    henka_physics_body_desc desc;
    const henka_vec3 downward_velocity = {0.0f, -0.15f, 0.0f};
    const henka_physics_contact* contacts;
    size_t contact_count = 0U;

    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(henka_physics_world_set_gravity(
        world, (henka_vec3){0.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);
    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(henka_physics_world_set_fixed_timestep(
        world, 1.0f / 60.0f) == HENKA_SUCCESS);
    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(henka_physics_world_set_continuous_collision(
        world, true) == HENKA_SUCCESS);
    if (traversal_created_first)
    {
        desc = henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC,
            henka_physics_collider_capsule(0.45f, 0.5f),
            (henka_vec3){0.0f, 0.951f, 0.0f});
        desc.linear_velocity = downward_velocity;
        HENKA_TEST_PHYSICS_ASSERT_CLEANUP(henka_physics_body_create(
            world, &desc, &character) == HENKA_SUCCESS);
    }
    desc = henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC,
        henka_physics_collider_box((henka_vec3){20.0f, 0.5f, 20.0f}),
        (henka_vec3){0.0f, -0.5f, 0.0f});
    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(henka_physics_body_create(
        world, &desc, &ground) == HENKA_SUCCESS);
    if (!traversal_created_first)
    {
        desc = henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC,
            henka_physics_collider_capsule(0.45f, 0.5f),
            (henka_vec3){0.0f, 0.951f, 0.0f});
        desc.linear_velocity = downward_velocity;
        HENKA_TEST_PHYSICS_ASSERT_CLEANUP(henka_physics_body_create(
            world, &desc, &character) == HENKA_SUCCESS);
    }
    if (enable_global_contacts)
    {
        HENKA_TEST_PHYSICS_ASSERT_CLEANUP(henka_physics_world_set_angular_collision(
            world, true) == HENKA_SUCCESS);
        desc = henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC,
            henka_physics_collider_oriented_box((henka_vec3){0.5f, 0.5f, 0.5f}),
            (henka_vec3){100.0f, 0.0f, 0.0f});
        HENKA_TEST_PHYSICS_ASSERT_CLEANUP(henka_physics_body_create(
            world, &desc, &remote_obb) == HENKA_SUCCESS);
    }

    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(henka_physics_prepare_character_motion(
        world, character, downward_velocity,
        (henka_physics_traversal_request){
            .active = true, .step_height = 0.0f, .snap_distance = 0.3f,
            .slope_cosine = 0.70710677f, .drive = {0.0f, 0.0f, 0.0f},
            .carry_x = 0.0f, .carry_z = 0.0f}) == HENKA_SUCCESS);
    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(henka_physics_body_get_state(
        world, character, &state) == HENKA_SUCCESS);
    contacts = henka_physics_world_get_contacts(world, &contact_count);
    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(state.grounded);
    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(fabsf(state.linear_velocity.y) <= 0.0001f);
    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(contacts != NULL && contact_count == 1U);
    if (traversal_created_first)
        HENKA_TEST_PHYSICS_ASSERT_CLEANUP(contacts[0].body_a == character &&
            contacts[0].body_b == ground && contacts[0].normal.y < -0.99f);
    else
        HENKA_TEST_PHYSICS_ASSERT_CLEANUP(contacts[0].body_a == ground &&
            contacts[0].body_b == character && contacts[0].normal.y > 0.99f);

cleanup:
    if (world != NULL) henka_physics_world_destroy(world);
}

static void henka_test_physics_traversal_support_does_not_rebound(void)
{
    henka_test_physics_traversal_support_does_not_rebound_case(false,false);
    henka_test_physics_traversal_support_does_not_rebound_case(false,true);
    henka_test_physics_traversal_support_does_not_rebound_case(true,false);
    henka_test_physics_traversal_support_does_not_rebound_case(true,true);
}

static void henka_test_physics_non_traversal_contact_keeps_restitution(void)
{
    henka_physics_world* world = NULL;
    henka_physics_body_id ground = HENKA_INVALID_PHYSICS_BODY_ID;
    henka_physics_body_id body = HENKA_INVALID_PHYSICS_BODY_ID;
    henka_physics_body_state state;
    henka_physics_body_desc desc;

    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(henka_physics_world_create(&world) == HENKA_SUCCESS);
    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(henka_physics_world_set_gravity(
        world, (henka_vec3){0.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);
    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(henka_physics_world_set_fixed_timestep(
        world, 1.0f / 60.0f) == HENKA_SUCCESS);
    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(henka_physics_world_set_continuous_collision(
        world, true) == HENKA_SUCCESS);
    desc = henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC,
        henka_physics_collider_box((henka_vec3){20.0f, 0.5f, 20.0f}),
        (henka_vec3){0.0f, -0.5f, 0.0f});
    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(henka_physics_body_create(
        world, &desc, &ground) == HENKA_SUCCESS);
    desc = henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC,
        henka_physics_collider_capsule(0.45f, 0.5f),
        (henka_vec3){0.0f, 0.951f, 0.0f});
    desc.linear_velocity.y = -0.15f;
    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(henka_physics_body_create(
        world, &desc, &body) == HENKA_SUCCESS);
    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(henka_physics_body_get_state(
        world, body, &state) == HENKA_SUCCESS);
    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(state.linear_velocity.y > 0.01f);

cleanup:
    if (world != NULL) henka_physics_world_destroy(world);
}

static void henka_test_physics_stationary_axis_rejection(void)
{
    const size_t allocations_before=henka_memory_get_allocation_count();
    henka_physics_world* world=NULL;

    /* Exercise swept triggers, prescribed nonblocking motion, and
     * discrete overlap using the same offset and scaled collider. */
    for (unsigned mode=0U;mode<3U;++mode)
    {
        const bool continuous=mode!=2U;
        const bool kinematic=mode==1U;
        henka_physics_body_id moving=HENKA_INVALID_PHYSICS_BODY_ID;
        henka_physics_body_id separated=HENKA_INVALID_PHYSICS_BODY_ID;
        henka_physics_body_id reached=HENKA_INVALID_PHYSICS_BODY_ID;
        henka_physics_body_state state={0};

        HENKA_TEST_PHYSICS_ASSERT_CLEANUP(
            henka_physics_world_create(&world)==HENKA_SUCCESS);
        HENKA_TEST_PHYSICS_ASSERT_CLEANUP(
            henka_physics_world_set_gravity(world,(henka_vec3){0,0,0})==HENKA_SUCCESS);
        HENKA_TEST_PHYSICS_ASSERT_CLEANUP(
            henka_physics_world_set_fixed_timestep(world,0.1f)==HENKA_SUCCESS);
        HENKA_TEST_PHYSICS_ASSERT_CLEANUP(
            henka_physics_world_set_continuous_collision(world,continuous)==HENKA_SUCCESS);

        henka_physics_body_desc desc=henka_test_physics_body(
            kinematic?HENKA_PHYSICS_BODY_KINEMATIC:HENKA_PHYSICS_BODY_DYNAMIC,
            henka_physics_collider_sphere(0.25f),
            (henka_vec3){continuous?-5.0f:0.0f,0,0});
        desc.transform.scale=(henka_vec3){2,1,1};
        desc.material=(henka_physics_material){0};
        desc.collider.offset=(henka_vec3){0,0.25f,0};
        desc.linear_velocity=(henka_vec3){continuous?100.0f:0.0f,0,0};
        HENKA_TEST_PHYSICS_ASSERT_CLEANUP(
            henka_physics_body_create(world,&desc,&moving)==HENKA_SUCCESS);

        desc=henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC,
            henka_physics_collider_sphere(0.5f),(henka_vec3){0,1.5f,0});
        desc.collider.is_trigger=!kinematic;
        HENKA_TEST_PHYSICS_ASSERT_CLEANUP(
            henka_physics_body_create(world,&desc,&separated)==HENKA_SUCCESS);
        desc.transform.position.y=1.0f;
        HENKA_TEST_PHYSICS_ASSERT_CLEANUP(
            henka_physics_body_create(world,&desc,&reached)==HENKA_SUCCESS);
        HENKA_TEST_PHYSICS_ASSERT_CLEANUP(
            henka_physics_world_step_fixed(world)==HENKA_SUCCESS);
        HENKA_TEST_PHYSICS_ASSERT_CLEANUP(
            henka_physics_body_get_state(world,moving,&state)==HENKA_SUCCESS);
        HENKA_TEST_PHYSICS_ASSERT_CLEANUP(
            fabsf(state.transform.position.x-(continuous?5.0f:0.0f))<0.0001f);

        const henka_physics_event_type event_type=kinematic?
            HENKA_PHYSICS_EVENT_COLLISION_ENTER:HENKA_PHYSICS_EVENT_TRIGGER_ENTER;
        HENKA_TEST_PHYSICS_ASSERT_CLEANUP(
            henka_test_count_pair_events(world,event_type,moving,separated)==0U);
        HENKA_TEST_PHYSICS_ASSERT_CLEANUP(
            henka_test_count_pair_events(world,event_type,moving,reached)==1U);

        henka_physics_world_destroy(world);
        world=NULL;
    }

cleanup:
    henka_physics_world_destroy(world);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count()==allocations_before);
}

static void henka_test_physics_broadphase_order_and_motion(void)
{
    const size_t baseline=henka_memory_get_allocation_count();
    henka_physics_world* world=NULL;
    /* Compare the direct and indexed path with the same authoritative
     * first three slots. The discrete response creates a later contact
     * that was not present in the original interval index. */
    for (unsigned mode=0U;mode<2U;++mode)
    {
        for (unsigned indexed=0U;indexed<2U;++indexed)
        {
            henka_physics_body_id moving=0U,first=0U,second=0U,ignored=0U;
            henka_physics_body_state state={0};
            HENKA_TEST_PHYSICS_ASSERT_CLEANUP(
                henka_physics_world_create(&world)==HENKA_SUCCESS);
            HENKA_TEST_PHYSICS_ASSERT_CLEANUP(
                henka_physics_world_set_gravity(world,(henka_vec3){0,0,0})==HENKA_SUCCESS);
            HENKA_TEST_PHYSICS_ASSERT_CLEANUP(
                henka_physics_world_set_fixed_timestep(world,0.1f)==HENKA_SUCCESS);
            HENKA_TEST_PHYSICS_ASSERT_CLEANUP(
                henka_physics_world_set_continuous_collision(world,mode!=0U)==HENKA_SUCCESS);
            henka_physics_body_desc desc=henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC,
                henka_physics_collider_sphere(0.5f),(henka_vec3){mode?-5.0f:0.0f,0,0});
            desc.material=(henka_physics_material){0};
            desc.linear_velocity.x=mode?100.0f:0.0f;
            HENKA_TEST_PHYSICS_ASSERT_CLEANUP(
                henka_physics_body_create(world,&desc,&moving)==HENKA_SUCCESS);

            desc=henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC,
                henka_physics_collider_sphere(0.5f),(henka_vec3){mode?-2.0f:0.25f,0,0});
            desc.material=(henka_physics_material){0};
            desc.collider.is_trigger=mode!=0U;
            HENKA_TEST_PHYSICS_ASSERT_CLEANUP(
                henka_physics_body_create(world,&desc,&first)==HENKA_SUCCESS);
            desc.transform.position.x=mode?2.0f:-1.25f;
            HENKA_TEST_PHYSICS_ASSERT_CLEANUP(
                henka_physics_body_create(world,&desc,&second)==HENKA_SUCCESS);

            if (indexed)
            {
                for (size_t i=0U;i<70U;++i)
                {
                    desc=henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC,
                        henka_physics_collider_sphere(0.25f),
                        (henka_vec3){(float)i*3.0f,20,0});
                    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(
                        henka_physics_body_create(world,&desc,&ignored)==HENKA_SUCCESS);
                }
                /* Non-sphere entries must retain the original narrowphase. */
                desc=henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC,
                    henka_physics_collider_box((henka_vec3){0.5f,0.5f,0.5f}),
                    (henka_vec3){0,100,0});
                HENKA_TEST_PHYSICS_ASSERT_CLEANUP(
                    henka_physics_body_create(world,&desc,&ignored)==HENKA_SUCCESS);
            }
            HENKA_TEST_PHYSICS_ASSERT_CLEANUP(
                henka_physics_world_step_fixed(world)==HENKA_SUCCESS);
            HENKA_TEST_PHYSICS_ASSERT_CLEANUP(
                henka_physics_body_get_state(world,moving,&state)==HENKA_SUCCESS);
            if (mode)
                HENKA_TEST_PHYSICS_ASSERT_CLEANUP(fabsf(state.transform.position.x-5.0f)<0.0001f);
            const henka_physics_event_type type=mode?
                HENKA_PHYSICS_EVENT_TRIGGER_ENTER:HENKA_PHYSICS_EVENT_COLLISION_ENTER;
            size_t count=0U;
            const henka_physics_event* events=henka_physics_world_get_events(world,&count);
            HENKA_TEST_PHYSICS_ASSERT_CLEANUP(count==2U && events!=NULL);
            HENKA_TEST_PHYSICS_ASSERT_CLEANUP(
                events[0].type==type && events[0].contact.body_a==moving &&
                events[0].contact.body_b==first);
            HENKA_TEST_PHYSICS_ASSERT_CLEANUP(
                events[1].type==type && events[1].contact.body_a==moving &&
                events[1].contact.body_b==second);
            henka_physics_world_destroy(world);
            world=NULL;
        }
    }

cleanup:
    henka_physics_world_destroy(world);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count()==baseline);
}

static void henka_test_physics_broadphase_allocation_fallback(void)
{
    const size_t baseline=henka_memory_get_allocation_count();
    henka_physics_world* world=NULL;
    henka_physics_body_id moving=0U;
    henka_physics_body_state state={0};
    size_t count=0U;
    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(
        henka_physics_world_create(&world)==HENKA_SUCCESS);
    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(
        henka_physics_world_set_gravity(world,(henka_vec3){0,0,0})==HENKA_SUCCESS);
    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(
        henka_physics_world_set_fixed_timestep(world,0.1f)==HENKA_SUCCESS);
    for (size_t i=0U;i<65U;++i)
    {
        henka_physics_body_id id=0U;
        henka_physics_body_desc desc=henka_test_physics_body(
            HENKA_PHYSICS_BODY_DYNAMIC,henka_physics_collider_sphere(0.25f),
            (henka_vec3){(float)i*3.0f,0,0});
        desc.material=(henka_physics_material){0};
        desc.linear_velocity.x=1.0f;
        HENKA_TEST_PHYSICS_ASSERT_CLEANUP(
            henka_physics_body_create(world,&desc,&id)==HENKA_SUCCESS);
        if (!i) moving=id;
    }

    /* On a new unlinked discrete world, allow the candidate body copy
     * and deny the optional index. Direct traversal must still succeed. */
    const size_t before=henka_memory_get_allocation_count();
    henka_memory_test_fail_after(1U);
    const henka_result fallback=henka_physics_world_step_fixed(world);
    henka_memory_test_disable_failures();
    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(fallback==HENKA_SUCCESS);
    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(
        henka_memory_get_allocation_count()==before);
    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(
        henka_physics_body_get_state(world,moving,&state)==HENKA_SUCCESS);
    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(
        fabsf(state.transform.position.x-0.1f)<0.00001f);
    (void)henka_physics_world_get_contacts(world,&count);
    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(count==0U);
    (void)henka_physics_world_get_events(world,&count);
    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(count==0U);

    /* Establish workspace, then deny any further allocations beyond
     * the candidate body copy. Reuse must preserve the simulation. */
    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(
        henka_physics_world_step_fixed(world)==HENKA_SUCCESS);
    const size_t indexed_allocations=henka_memory_get_allocation_count();
    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(indexed_allocations==before+1U);
    henka_memory_test_fail_after(1U);
    const henka_result reused=henka_physics_world_step_fixed(world);
    henka_memory_test_disable_failures();
    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(reused==HENKA_SUCCESS);
    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(
        henka_memory_get_allocation_count()==indexed_allocations);
    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(
        henka_physics_body_get_state(world,moving,&state)==HENKA_SUCCESS);
    HENKA_TEST_PHYSICS_ASSERT_CLEANUP(
        fabsf(state.transform.position.x-0.3f)<0.00001f);

cleanup:
    henka_physics_world_destroy(world);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count()==baseline);
}

#undef HENKA_TEST_PHYSICS_ASSERT_CLEANUP

static void henka_test_physics_continuous_plane(void)
{
    henka_physics_world* w=NULL;
    henka_physics_body_id body,plane;
    henka_physics_body_state state;
    HENKA_TEST_ASSERT(henka_physics_world_create(&w)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_continuous_collision(w,true)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_fixed_timestep(w,0.1f)==HENKA_SUCCESS);
    henka_physics_body_desc desc=henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC,
        henka_physics_collider_plane((henka_vec3){0,1,0},0),(henka_vec3){0,0,0});
    desc.material=(henka_physics_material){0,0,0,0,0};
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&plane)==HENKA_SUCCESS);
    desc=henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC,
        henka_physics_collider_capsule(0.25f,0.5f),(henka_vec3){0,10,0});
    desc.linear_velocity.y=-200;desc.material=(henka_physics_material){0,0,0,0,0};
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&body)==HENKA_SUCCESS);
    for (size_t i=0;i<20;++i)
    {
        HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_body_get_state(w,body,&state)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(state.transform.position.y,0.75f,0.00002f);
        HENKA_TEST_ASSERT(state.grounded && fabsf(state.linear_velocity.y)<0.00001f);
    }
    henka_physics_world_destroy(w);
}

static void henka_test_physics_continuous_mesh(void)
{
    const henka_vec3 vertices[]={{0,-3,-3},{0,3,-3},{0,3,3},{0,-3,3}};
    const uint32_t indices[]={0,1,2,0,2,3};
    const henka_physics_collider_desc shapes[]={
        henka_physics_collider_sphere(0.25f),henka_physics_collider_capsule(0.25f,0.5f),
        henka_physics_collider_box((henka_vec3){0.25f,0.5f,0.25f})};
    for (size_t i=0;i<3U;++i)
    {
        henka_physics_world* w=NULL;
        henka_physics_body_id mesh,body;
        henka_physics_body_state state;
        HENKA_TEST_ASSERT(henka_physics_world_create(&w)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_set_continuous_collision(w,true)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_set_gravity(w,(henka_vec3){0,0,0})==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_set_fixed_timestep(w,0.1f)==HENKA_SUCCESS);
        henka_physics_body_desc desc=henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC,
            henka_physics_collider_triangle_mesh(vertices,4,indices,6),(henka_vec3){0,0,0});
        desc.material=(henka_physics_material){0,0,0,0,0};
        HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&mesh)==HENKA_SUCCESS);
        desc=henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC,shapes[i],(henka_vec3){-5,0,0.5f});
        desc.material=(henka_physics_material){0,0,0,0,0};desc.linear_velocity=(henka_vec3){100,0,0};
        HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&body)==HENKA_SUCCESS);
        henka_physics_sweep_hit hit;
        HENKA_TEST_ASSERT(henka_physics_body_sweep_against(w,body,mesh,(henka_vec3){10,0,0},false,&hit)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(hit.hit && fabs(hit.fraction-0.475)<1e-6 && hit.normal.x<-0.99f);
        HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_body_get_state(w,body,&state)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(state.transform.position.x,-0.25f,0.0001f);
        HENKA_TEST_ASSERT(fabsf(state.linear_velocity.x)<0.0001f);
        HENKA_TEST_ASSERT(henka_test_count_pair_events(w,HENKA_PHYSICS_EVENT_COLLISION_ENTER,body,mesh)==1);
        HENKA_TEST_ASSERT(henka_physics_body_sweep_against(w,body,mesh,(henka_vec3){-1,0,0},false,&hit)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(!hit.hit || hit.penetration<0.0001f);
        henka_physics_world_destroy(w);
    }
}

static void henka_test_physics_continuous_rollback(void)
{
    henka_scene* scene=NULL;
    henka_physics_world* w=NULL;
    henka_physics_body_id body,left,right;
    henka_test_physics_snapshot before,after;
    HENKA_TEST_ASSERT(henka_scene_create(&scene)==HENKA_SUCCESS);
    const henka_entity entity=henka_scene_create_entity_named(scene,"CCD bounded bounce");
    HENKA_TEST_ASSERT(entity!=HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_physics_world_create(&w)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_continuous_collision(w,true)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(w,(henka_vec3){0,0,0})==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_fixed_timestep(w,1)==HENKA_SUCCESS);
    henka_physics_body_desc desc=henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC,
        henka_physics_collider_box((henka_vec3){0.1f,3,3}),(henka_vec3){-1,0,0});
    desc.material=(henka_physics_material){1,0,0,0,0};
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&left)==HENKA_SUCCESS);
    desc.transform.position.x=1;
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&right)==HENKA_SUCCESS);
    desc=henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC,
        henka_physics_collider_sphere(0.2f),(henka_vec3){0,0,0});
    desc.material=(henka_physics_material){1,0,0,0,0};
    desc.linear_velocity.x=1000;desc.linked_scene=scene;desc.linked_entity=entity;
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&body)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_capture_physics_snapshot(w,body,left,scene,entity,&before));
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_ERROR_LIMIT);
    HENKA_TEST_ASSERT(henka_test_capture_physics_snapshot(w,body,left,scene,entity,&after));
    HENKA_TEST_ASSERT(henka_test_physics_snapshots_equal(&before,&after));
    HENKA_TEST_ASSERT(henka_physics_body_set_linear_velocity(w,body,(henka_vec3){1,0,0})==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
    henka_physics_body_state state;
    HENKA_TEST_ASSERT(henka_physics_body_get_state(w,body,&state)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.transform.position.x,0.4f,0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.linear_velocity.x,-1,0.0001f);
    HENKA_TEST_ASSERT(henka_test_count_pair_events(w,HENKA_PHYSICS_EVENT_COLLISION_ENTER,body,right)==1);
    henka_physics_world_destroy(w);henka_scene_destroy(scene);
}

static void henka_test_physics_continuous_query_boundaries(void)
{
    henka_physics_world* w=NULL;
    henka_physics_body_id body,terrain,corner_body,filtered_body;
    int32_t heights[]={0,0,0,0};
    HENKA_TEST_ASSERT(henka_physics_world_create(&w)==HENKA_SUCCESS);
    henka_physics_body_desc desc=henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC,
        henka_physics_collider_sphere(0.5f),(henka_vec3){-5,2,0});
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&body)==HENKA_SUCCESS);
    desc=henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC,
        henka_physics_collider_heightfield(2,2,1,heights,(henka_vec3){0,0,0}),(henka_vec3){0,0,0});
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&terrain)==HENKA_SUCCESS);
    henka_physics_sweep_hit hit={0};hit.body=99;hit.fraction=0.75;
    const henka_physics_sweep_hit saved=hit;
    HENKA_TEST_ASSERT(henka_physics_world_sweep_body(w,body,(henka_vec3){NAN,0,0},false,&hit)==HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(hit.body==saved.body && hit.fraction==saved.fraction && !hit.hit);
    HENKA_TEST_ASSERT(henka_physics_world_sweep_body(w,body,(henka_vec3){10,0,0},false,&hit)==HENKA_SUCCESS && !hit.hit);
    HENKA_TEST_ASSERT(henka_physics_body_destroy(w,terrain)==HENKA_SUCCESS);
    desc=henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC,
        henka_physics_collider_box((henka_vec3){0.5f,0.5f,0.5f}),(henka_vec3){0,2.9f,0.9f});
    /* Inflated AABB intersects; the real rounded corner does not. */
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&corner_body)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_sweep_against(w,body,corner_body,(henka_vec3){10,0,0},false,&hit)==HENKA_SUCCESS && !hit.hit);
    desc.transform.position=(henka_vec3){3,2,0};desc.collider.layer=2U;desc.collider.mask=2U;
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&filtered_body)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_sweep_body(w,body,(henka_vec3){10,0,0},false,&hit)==HENKA_SUCCESS && !hit.hit);
    henka_physics_world_destroy(w);
}

static void henka_test_physics_runtime_joints(void)
{
    for (int kind=HENKA_PHYSICS_JOINT_DISTANCE;kind<=HENKA_PHYSICS_JOINT_SLIDER;++kind)
    {
        henka_physics_world* w=NULL;
        henka_physics_body_id a,b;
        henka_physics_joint_id joint;
        henka_physics_body_state state;
        henka_physics_joint_state config;
        HENKA_TEST_ASSERT(henka_physics_world_create(&w)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_set_gravity(w,(henka_vec3){0,0,0})==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_set_continuous_collision(w,true)==HENKA_SUCCESS);
        henka_physics_body_desc desc=henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC,
            henka_physics_collider_sphere(0.5f),(henka_vec3){0,0,0});
        desc.collider.mask=0;desc.material=(henka_physics_material){0,0,0,0,0};
        HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&a)==HENKA_SUCCESS);
        desc.type=HENKA_PHYSICS_BODY_DYNAMIC;desc.transform.position.x=2;
        HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&b)==HENKA_SUCCESS);
        henka_physics_joint_desc j={0};
        j.type=(henka_physics_joint_type)kind;j.body_a=a;j.body_b=b;j.axis=(henka_vec3){1,0,0};
        j.rest_length=2;j.stiffness=40;j.damping=12;
        if (kind==HENKA_PHYSICS_JOINT_FIXED || kind==HENKA_PHYSICS_JOINT_HINGE) j.anchor_a.x=2;
        if (kind==HENKA_PHYSICS_JOINT_SLIDER)
        {j.limits_enabled=true;j.lower_limit=1;j.upper_limit=3;}
        HENKA_TEST_ASSERT(henka_physics_joint_create(w,&j,&joint)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_get_joint_count(w)==1);
        HENKA_TEST_ASSERT(henka_physics_joint_get_state(w,joint,&config)==HENKA_SUCCESS && config.desc.type==j.type);
        HENKA_TEST_ASSERT(henka_physics_body_set_type(w,b,HENKA_PHYSICS_BODY_STATIC)==HENKA_ERROR_INVALID_STATE);
        HENKA_TEST_ASSERT(henka_physics_body_set_linear_velocity(w,b,(henka_vec3){3,0,0})==HENKA_SUCCESS);
        if (kind==HENKA_PHYSICS_JOINT_FIXED || kind==HENKA_PHYSICS_JOINT_HINGE || kind==HENKA_PHYSICS_JOINT_SLIDER)
            HENKA_TEST_ASSERT(henka_physics_body_set_angular_velocity(w,b,(henka_vec3){2,3,4})==HENKA_SUCCESS);
        for (size_t i=0;i<180U;++i) HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_body_get_state(w,b,&state)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(state.transform.position.x,kind==HENKA_PHYSICS_JOINT_SLIDER?3.0f:2.0f,0.002f);
        HENKA_TEST_ASSERT(fabsf(state.linear_velocity.x)<0.002f);
        if (kind==HENKA_PHYSICS_JOINT_FIXED || kind==HENKA_PHYSICS_JOINT_SLIDER)
        {
            HENKA_TEST_ASSERT(fabsf(state.angular_velocity.x)<0.001f && fabsf(state.angular_velocity.y)<0.001f &&
                fabsf(state.angular_velocity.z)<0.001f);
            HENKA_TEST_ASSERT_FLOAT_CLOSE(fabsf(state.transform.rotation.w),1,0.001f);
        }
        if (kind==HENKA_PHYSICS_JOINT_HINGE)
        {
            HENKA_TEST_ASSERT_FLOAT_CLOSE(state.angular_velocity.x,2,0.001f);
            HENKA_TEST_ASSERT(fabsf(state.angular_velocity.y)<0.001f && fabsf(state.angular_velocity.z)<0.001f);
            HENKA_TEST_ASSERT(fabsf(state.transform.rotation.x)>0.05f);
        }
        HENKA_TEST_ASSERT(henka_physics_world_reset(w)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_joint_get_state(w,joint,&config)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_body_destroy(w,a)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_get_joint_count(w)==0);
        HENKA_TEST_ASSERT(henka_physics_joint_get_state(w,joint,&config)==HENKA_ERROR_INVALID_ARGUMENT);
        HENKA_TEST_ASSERT(henka_physics_body_destroy(w,b)==HENKA_SUCCESS);
        henka_physics_world_destroy(w);
    }
}

/* A ground impact on one endpoint must propagate through the hard
 * joint before the candidate is published. The other sphere cannot
 * collide with its partner, so contact alone cannot stop it. */
static void henka_test_physics_coupled_ground_joint(void)
{
    for (unsigned mode=0;mode<2;++mode)
    {
        henka_physics_world* w=NULL;
        henka_physics_body_id floor,lower,upper;
        henka_physics_joint_id joint;
        henka_physics_body_state a,b;
        HENKA_TEST_ASSERT(henka_physics_world_create(&w)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_set_gravity(w,(henka_vec3){0,-9.81f,0})==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_set_continuous_collision(w,mode!=0)==HENKA_SUCCESS);
        henka_physics_body_desc desc=henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC,
            henka_physics_collider_plane((henka_vec3){0,1,0},0),(henka_vec3){0,0,0});
        desc.collider.layer=1;desc.collider.mask=2;
        desc.material=(henka_physics_material){0,0,0,0,0};
        HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&floor)==HENKA_SUCCESS);
        desc=henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC,
            henka_physics_collider_sphere(0.5f),(henka_vec3){0,0.5f,0});
        desc.collider.layer=2;desc.collider.mask=1;
        desc.material=(henka_physics_material){0,0,0,0,0};
        HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&lower)==HENKA_SUCCESS);
        desc.transform.position.y=1.5f;
        HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&upper)==HENKA_SUCCESS);
        henka_physics_joint_desc j={0};
        j.type=HENKA_PHYSICS_JOINT_DISTANCE;
        j.body_a=lower;j.body_b=upper;j.rest_length=1;
        HENKA_TEST_ASSERT(henka_physics_joint_create(w,&j,&joint)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_body_set_linear_velocity(w,lower,(henka_vec3){0,-4,0})==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_body_set_linear_velocity(w,upper,(henka_vec3){0,-4,0})==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_body_get_state(w,lower,&a)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_body_get_state(w,upper,&b)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(a.linear_velocity.y>=-0.001f && b.linear_velocity.y>=-0.001f);
        for (size_t tick=0;tick<120U;++tick)
        {
            HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
        }
        HENKA_TEST_ASSERT(henka_physics_body_get_state(w,lower,&a)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_body_get_state(w,upper,&b)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(a.transform.position.y,0.5f,0.015f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(b.transform.position.y-a.transform.position.y,1,0.015f);
        const bool settled=fabsf(a.linear_velocity.y)<0.03f && fabsf(b.linear_velocity.y)<0.03f;
        if (!settled)
            fprintf(stderr,"coupled ground joint mode=%u: lower(y=%.9g, vy=%.9g) upper(y=%.9g, vy=%.9g)\n",
                mode,(double)a.transform.position.y,(double)a.linear_velocity.y,
                (double)b.transform.position.y,(double)b.linear_velocity.y);
        HENKA_TEST_ASSERT(settled);

        /* An isolated impact and a final sample do not prove sustained
         * joint/support stability. Keep the same physical fixture for
         * another eight simulated seconds and check every accepted tick,
         * in both discrete and continuous modes. */
        for (size_t tick = 0U; tick < 480U; ++tick)
        {
            HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_physics_body_get_state(w, lower, &a) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_physics_body_get_state(w, upper, &b) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT_FLOAT_CLOSE(a.transform.position.y, 0.5f, 0.015f);
            HENKA_TEST_ASSERT_FLOAT_CLOSE(b.transform.position.y - a.transform.position.y, 1.0f, 0.015f);
            HENKA_TEST_ASSERT(fabsf(a.linear_velocity.y) < 0.03f && fabsf(b.linear_velocity.y) < 0.03f);
            HENKA_TEST_ASSERT(isfinite(a.transform.position.x) && isfinite(b.transform.position.x));
            HENKA_TEST_ASSERT(isfinite(a.transform.position.z) && isfinite(b.transform.position.z));
        }
        henka_physics_world_destroy(w);
    }
}

/* Equal TOIs must share a batch, including when two planes constrain
 * the same body. The third axis must remain unconstrained. */
static void henka_test_physics_ccd_warm_start(void)
{
    henka_physics_world* w=NULL;
    henka_physics_body_id floor,body;
    henka_physics_body_state state;
    HENKA_TEST_ASSERT(henka_physics_world_create(&w)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(w,(henka_vec3){0,-8,0})==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_fixed_timestep(w,0.015625f)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_continuous_collision(w,true)==HENKA_SUCCESS);
    henka_physics_body_desc desc=henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC,
        henka_physics_collider_oriented_box((henka_vec3){2,0.5f,2}),(henka_vec3){0,-0.5f,0});
    desc.material=(henka_physics_material){0,0,0,0,0};
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&floor)==HENKA_SUCCESS);
    desc=henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC,
        henka_physics_collider_sphere(0.5f),(henka_vec3){0,0.5f,0});
    desc.material=(henka_physics_material){0,0,0,0,0};
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&body)==HENKA_SUCCESS);
    for (size_t i=0;i<8U;++i)
    {
        HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
        const henka_physics_contact_solver_stats stats=henka_physics_world_get_contact_solver_stats(w);
        HENKA_TEST_ASSERT(stats.impact_batches==1U && stats.impact_pairs==1U);
        HENKA_TEST_ASSERT(stats.impact_warm_started_rows==(i?1U:0U));
        HENKA_TEST_ASSERT(stats.warm_started_rows==stats.impact_warm_started_rows);
        HENKA_TEST_ASSERT(henka_physics_body_get_state(w,body,&state)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(state.transform.position.y,0.5f,0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(state.linear_velocity.y,0,0.0001f);
        HENKA_TEST_ASSERT(state.grounded);
    }
    /* A successful external mutation invalidates the prior support. */
    HENKA_TEST_ASSERT(henka_physics_body_set_material(w,body,desc.material)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_get_contact_solver_stats(w).impact_warm_started_rows==0U);
    HENKA_TEST_ASSERT(henka_physics_world_reset(w)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_get_contact_solver_stats(w).impact_batches==0U);
    henka_physics_world_destroy(w);
}

static void henka_test_physics_simultaneous_impacts(void)
{
    for (unsigned order=0;order<2U;++order)
    {
        henka_physics_world* w=NULL;
        henka_physics_body_id planes[2],body;
        henka_physics_body_state state;
        HENKA_TEST_ASSERT(henka_physics_world_create(&w)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_set_continuous_collision(w,true)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_set_gravity(w,(henka_vec3){0,0,0})==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_set_fixed_timestep(w,0.125f)==HENKA_SUCCESS);
        for (unsigned i=0;i<2U;++i)
        {
            const unsigned k=order?1U-i:i;
            const henka_vec3 n=k?(henka_vec3){0,1,0}:(henka_vec3){1,0,0};
            henka_physics_body_desc desc=henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC,
                henka_physics_collider_plane(n,0),(henka_vec3){0,0,0});
            desc.material=(henka_physics_material){0,0,0,0,0};
            HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&planes[k])==HENKA_SUCCESS);
        }
        henka_physics_body_desc desc=henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC,
            henka_physics_collider_sphere(0.5f),(henka_vec3){1,1,0});
        desc.material=(henka_physics_material){0,0,0,0,0};
        desc.linear_velocity=(henka_vec3){-8,-8,2};
        HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&body)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_body_get_state(w,body,&state)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(state.transform.position.x,0.5f,0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(state.transform.position.y,0.5f,0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(state.transform.position.z,0.25f,0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(state.linear_velocity.x,0,0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(state.linear_velocity.y,0,0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(state.linear_velocity.z,2,0.0001f);
        const henka_physics_contact_solver_stats stats=henka_physics_world_get_contact_solver_stats(w);
        HENKA_TEST_ASSERT(stats.impact_batches==1U && stats.impact_pairs==2U && stats.impact_rows==2U);
        for (size_t i=0;i<2U;++i)
            HENKA_TEST_ASSERT(henka_test_count_pair_events(w,HENKA_PHYSICS_EVENT_COLLISION_ENTER,planes[i],body)==1U);
        henka_physics_world_destroy(w);
    }
}

/* Coplanar triangles at a single time share the actual face patch. */
static void henka_test_physics_continuous_mesh_face_patch(void)
{
    const henka_vec3 vertices[]={{-3,0,-3},{3,0,-3},{3,0,3},{-3,0,3}};
    const uint32_t indices[]={0,1,2,0,2,3};
    henka_physics_world* w=NULL;
    henka_physics_body_id mesh,body;
    henka_physics_body_state state;
    HENKA_TEST_ASSERT(henka_physics_world_create(&w)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_continuous_collision(w,true)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(w,(henka_vec3){0,0,0})==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_fixed_timestep(w,0.125f)==HENKA_SUCCESS);
    henka_physics_body_desc desc=henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC,
        henka_physics_collider_triangle_mesh(vertices,4U,indices,6U),(henka_vec3){0,0,0});
    desc.material=(henka_physics_material){0,0,0,0,0};
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&mesh)==HENKA_SUCCESS);
    desc=henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC,
        henka_physics_collider_oriented_box((henka_vec3){0.5f,0.5f,0.5f}),(henka_vec3){0,1,0});
    desc.material=(henka_physics_material){0,0,0,0,0};
    desc.linear_velocity.y=-8;
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&body)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(w,body,&state)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.transform.position.y,0.5f,0.001f);
    HENKA_TEST_ASSERT(fabsf(state.linear_velocity.y)<0.05f);
    HENKA_TEST_ASSERT(henka_vec3_length(state.angular_velocity)<0.05f);
    const henka_physics_contact_solver_stats stats=henka_physics_world_get_contact_solver_stats(w);
    HENKA_TEST_ASSERT(stats.impact_batches>=1U && stats.impact_rows>=4U);
    HENKA_TEST_ASSERT(henka_test_count_pair_events(w,HENKA_PHYSICS_EVENT_COLLISION_ENTER,mesh,body)==1U);
    henka_physics_world_destroy(w);
}

static void henka_test_physics_coupled_mid_tick_impact(void)
{
    henka_physics_world* w=NULL;
    henka_physics_body_id floor,lower,upper;
    henka_physics_joint_id joint;
    henka_physics_body_state a,b;
    HENKA_TEST_ASSERT(henka_physics_world_create(&w)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(w,(henka_vec3){0,0,0})==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_continuous_collision(w,true)==HENKA_SUCCESS);
    henka_physics_body_desc desc=henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC,
        henka_physics_collider_plane((henka_vec3){0,1,0},0),(henka_vec3){0,0,0});
    desc.collider.layer=1;desc.collider.mask=2;
    desc.material=(henka_physics_material){0,0,0,0,0};
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&floor)==HENKA_SUCCESS);
    desc=henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC,
        henka_physics_collider_sphere(0.5f),(henka_vec3){0,1,0});
    desc.collider.layer=2;desc.collider.mask=1;
    desc.material=(henka_physics_material){0,0,0,0,0};
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&lower)==HENKA_SUCCESS);
    desc.transform.position.y=2;
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&upper)==HENKA_SUCCESS);
    henka_physics_joint_desc j={0};
    j.type=HENKA_PHYSICS_JOINT_DISTANCE;
    j.body_a=lower;j.body_b=upper;j.rest_length=1;
    HENKA_TEST_ASSERT(henka_physics_joint_create(w,&j,&joint)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_set_linear_velocity(w,lower,(henka_vec3){0,-60,0})==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_set_linear_velocity(w,upper,(henka_vec3){0,-60,0})==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(w,lower,&a)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(w,upper,&b)==HENKA_SUCCESS);
    /* The lower body reaches the floor mid-tick. Merely projecting
     * velocities at the final pose leaves a large joint length error. */
    HENKA_TEST_ASSERT_FLOAT_CLOSE(a.transform.position.y,0.5f,0.002f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(b.transform.position.y-a.transform.position.y,1,0.002f);
    HENKA_TEST_ASSERT(fabsf(a.linear_velocity.y)<0.03f && fabsf(b.linear_velocity.y)<0.03f);
    HENKA_TEST_ASSERT(henka_test_count_pair_events(w,HENKA_PHYSICS_EVENT_COLLISION_ENTER,floor,lower)==1U);
    henka_physics_world_destroy(w);
}

static void henka_test_physics_joint_capacity(void)
{
    henka_physics_world* w=NULL;
    henka_physics_body_id a,b;
    henka_physics_joint_id joints[HENKA_PHYSICS_MAX_JOINTS],id;
    HENKA_TEST_ASSERT(henka_physics_world_create(&w)==HENKA_SUCCESS);
    henka_physics_body_desc desc=henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC,
        henka_physics_collider_sphere(0.5f),(henka_vec3){0,0,0});
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&a)==HENKA_SUCCESS);
    desc.transform.position.x=2;
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&b)==HENKA_SUCCESS);
    henka_physics_joint_desc j={0};j.body_a=a;j.body_b=b;j.rest_length=2;
    for (size_t i=0;i<HENKA_PHYSICS_MAX_JOINTS;++i)
        HENKA_TEST_ASSERT(henka_physics_joint_create(w,&j,&joints[i])==HENKA_SUCCESS);
    id=999;
    HENKA_TEST_ASSERT(henka_physics_joint_create(w,&j,&id)==HENKA_ERROR_LIMIT && id==999);
    HENKA_TEST_ASSERT(henka_physics_joint_destroy(w,joints[0])==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_joint_create(w,&j,&id)==HENKA_SUCCESS && id>joints[HENKA_PHYSICS_MAX_JOINTS-1]);
    HENKA_TEST_ASSERT(henka_physics_body_destroy(w,b)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_get_joint_count(w)==0);
    henka_physics_world_destroy(w);
}

static void henka_test_physics_owned_geometry_failure(void)
{
    henka_physics_world* w=NULL;
    henka_physics_body_id terrain,mesh,other;
    int32_t heights[]={100,200,300,400};
    const henka_vec3 vertices[]={{0,0,0},{1,0,0},{0,0,1}};
    const uint32_t indices[]={0,1,2};
    const size_t baseline=henka_memory_get_allocation_count();
    HENKA_TEST_ASSERT(henka_physics_world_create(&w)==HENKA_SUCCESS);
    henka_physics_body_desc desc=henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC,
        henka_physics_collider_heightfield(2,2,1,heights,(henka_vec3){0,0,0}),(henka_vec3){0,0,0});
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&terrain)==HENKA_SUCCESS);
    desc.collider=henka_physics_collider_triangle_mesh(vertices,3,indices,3);
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&mesh)==HENKA_SUCCESS);
    desc.collider=henka_physics_collider_heightfield(2,2,1,heights,(henka_vec3){0,0,0});
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&other)==HENKA_SUCCESS);
    const size_t owned=henka_memory_get_allocation_count();
    for (size_t fail=1;fail<=4;++fail)
    {
        henka_memory_test_fail_after(fail);
        const henka_result result=henka_physics_world_step_fixed(w);
        henka_memory_test_disable_failures();
        HENKA_TEST_ASSERT(result==HENKA_ERROR_OUT_OF_MEMORY);
        HENKA_TEST_ASSERT(henka_memory_get_allocation_count()==owned);
        henka_physics_body_state state;
        HENKA_TEST_ASSERT(henka_physics_body_get_state(w,terrain,&state)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(state.collider.data.heightfield.heights_millimeters[3]==400);
        HENKA_TEST_ASSERT(henka_physics_body_get_state(w,mesh,&state)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(state.collider.data.triangle_mesh.vertices[1].x==1);
        HENKA_TEST_ASSERT(state.collider.data.triangle_mesh.indices[2]==2);
        HENKA_TEST_ASSERT(henka_physics_body_get_state(w,other,&state)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(state.collider.data.heightfield.heights_millimeters[0]==100);
    }
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
    henka_physics_world_destroy(w);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count()==baseline);
}

static void henka_test_physics_continuous_heightfield(void)
{
    int32_t heights[]={0,0,0,0,0,0,0,0,0};
    const henka_physics_collider_desc shapes[]={
        henka_physics_collider_sphere(0.25f),henka_physics_collider_capsule(0.25f,0.5f),
        henka_physics_collider_box((henka_vec3){0.25f,0.5f,0.25f})};
    const float supports[]={0.25f,0.75f,0.5f};
    for (size_t i=0;i<3U;++i)
    {
        henka_physics_world* w=NULL;
        henka_physics_body_id terrain,body;
        henka_physics_body_state state;
        HENKA_TEST_ASSERT(henka_physics_world_create(&w)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_set_continuous_collision(w,true)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_set_fixed_timestep(w,0.1f)==HENKA_SUCCESS);
        henka_physics_body_desc desc=henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC,
            henka_physics_collider_heightfield(3,3,1,heights,(henka_vec3){-1,0,-1}),(henka_vec3){0,0,0});
        desc.material=(henka_physics_material){0,0,0,0,0};
        HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&terrain)==HENKA_SUCCESS);
        desc=henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC,shapes[i],(henka_vec3){0,10,0});
        desc.material=(henka_physics_material){0,0,0,0,0};desc.linear_velocity.y=-200;
        HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&body)==HENKA_SUCCESS);
        henka_physics_sweep_hit hit;
        HENKA_TEST_ASSERT(henka_physics_body_sweep_against(w,body,terrain,(henka_vec3){0,-20,0},false,&hit)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(hit.hit && fabs(hit.fraction-(10-supports[i])/20)<1e-6 && hit.normal.y>0.99f);
        for (size_t tick=0;tick<20U;++tick)
        {
            HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_physics_body_get_state(w,body,&state)==HENKA_SUCCESS);
            HENKA_TEST_ASSERT_FLOAT_CLOSE(state.transform.position.y,supports[i],0.00002f);
            HENKA_TEST_ASSERT(state.grounded && fabsf(state.linear_velocity.y)<0.00001f);
        }
        henka_physics_world_destroy(w);
    }
    /* The bilinear saddle has a high interior along the diagonal even
     * when both endpoint samples are low. An endpoint test misses it. */
    henka_physics_world* w=NULL;
    henka_physics_body_id terrain,body;
    int32_t saddle[]={0,4000,4000,0};
    HENKA_TEST_ASSERT(henka_physics_world_create(&w)==HENKA_SUCCESS);
    henka_physics_body_desc desc=henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC,
        henka_physics_collider_heightfield(2,2,1,saddle,(henka_vec3){0,0,0}),(henka_vec3){0,0,0});
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&terrain)==HENKA_SUCCESS);
    desc=henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC,henka_physics_collider_sphere(0.25f),(henka_vec3){0,1.25f,0});
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&body)==HENKA_SUCCESS);
    henka_physics_sweep_hit hit;
    HENKA_TEST_ASSERT(henka_physics_world_sweep_body(w,body,(henka_vec3){1,0,1},false,&hit)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(hit.hit && fabs(hit.fraction-(1-sqrt(0.5))/2)<1e-6 && hit.normal.y>0);
    henka_physics_world_destroy(w);
}

static void henka_test_physics_oriented_box(void)
{
    henka_physics_world* w=NULL;
    henka_physics_body_id box,body;
    henka_physics_body_state state;
    HENKA_TEST_ASSERT(henka_physics_world_create(&w)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(w,(henka_vec3){0,0,0})==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_fixed_timestep(w,0.1f)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_continuous_collision(w,true)==HENKA_SUCCESS);
    henka_physics_body_desc desc=henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC,
        henka_physics_collider_oriented_box((henka_vec3){2,1,0.25f}),(henka_vec3){0,0,0});
    desc.transform.rotation=henka_quat_from_axis_angle((henka_vec3){0,1,0},1.57079632679f);
    desc.material=(henka_physics_material){0,0,0,0,0};
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&box)==HENKA_SUCCESS);
    henka_physics_raycast_hit ray;
    HENKA_TEST_ASSERT(henka_physics_world_raycast(w,(henka_ray){{-5,0,0},{1,0,0}},10,1,&ray)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(ray.hit && ray.body==box && fabsf(ray.distance-4.75f)<0.0001f && ray.normal.x<-0.99f);
    desc=henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC,
        henka_physics_collider_capsule(0.25f,0.5f),(henka_vec3){-5,0,0});
    desc.material=(henka_physics_material){0,0,0,0,0};desc.linear_velocity.x=100;
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&body)==HENKA_SUCCESS);
    henka_physics_sweep_hit hit;
    HENKA_TEST_ASSERT(henka_physics_world_sweep_body(w,body,(henka_vec3){10,0,0},false,&hit)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(hit.hit && fabs(hit.fraction-0.45)<1e-6 && hit.normal.x<-0.99f);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(w,body,&state)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.transform.position.x,-0.5f,0.0002f);
    HENKA_TEST_ASSERT(henka_physics_body_destroy(w,body)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_destroy(w,box)==HENKA_SUCCESS);
    /* A torque on a 2 x 4 x 6 box of mass one about Z has I=5/3. */
    desc=henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC,
        henka_physics_collider_oriented_box((henka_vec3){1,2,3}),(henka_vec3){0,0,0});
    desc.material=(henka_physics_material){0,0,0,0,0};
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&box)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_apply_torque(w,box,(henka_vec3){0,0,10})==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(w,box,&state)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.angular_velocity.z,0.6f,0.00001f);
    HENKA_TEST_ASSERT(fabsf(state.transform.rotation.z)>0.02f);
    henka_physics_world_destroy(w);
}

/* Wide-face contact uses actual clipped vertices, not arbitrary
 * corner torque. Friction is bounded by accumulated normal impulse
 * in two tangent dimensions and pair events remain singular. */
static void henka_test_physics_contact_patch(void)
{
    for (unsigned surface=0;surface<2U;++surface)
        for (unsigned friction=0;friction<2U;++friction)
        {
            henka_physics_world* w=NULL;
            henka_physics_body_id ground,body;
            henka_physics_body_state state;
            HENKA_TEST_ASSERT(henka_physics_world_create(&w)==HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_physics_world_set_gravity(w,(henka_vec3){0,0,0})==HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_physics_world_set_fixed_timestep(w,0.05f)==HENKA_SUCCESS);
            henka_physics_body_desc desc=henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC,
                surface?henka_physics_collider_oriented_box((henka_vec3){1.5f,0.5f,1.5f}):
                    henka_physics_collider_plane((henka_vec3){0,1,0},0),
                (henka_vec3){0,surface?-0.5f:0,0});
            desc.material=(henka_physics_material){0,friction?0.8f:0,friction?0.6f:0,0,0};
            HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&ground)==HENKA_SUCCESS);
            desc=henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC,
                henka_physics_collider_oriented_box((henka_vec3){1.5f,0.5f,1.5f}),
                (henka_vec3){0,0.65f,0});
            desc.transform.rotation=henka_quat_from_axis_angle((henka_vec3){0,1,0},0.4f);
            desc.material=(henka_physics_material){0,friction?0.8f:0,friction?0.6f:0,0,0};
            desc.linear_velocity=(henka_vec3){friction?2.0f:0.0f,-4.0f,friction?1.0f:0.0f};
            HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&body)==HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_physics_body_get_state(w,body,&state)==HENKA_SUCCESS);
            HENKA_TEST_ASSERT(state.grounded && fabsf(state.linear_velocity.y)<0.04f);
            if (!friction)
            {
                HENKA_TEST_ASSERT(fabsf(state.angular_velocity.x)<0.04f);
                HENKA_TEST_ASSERT(fabsf(state.angular_velocity.z)<0.04f);
                HENKA_TEST_ASSERT(fabsf(state.linear_velocity.x)<0.001f);
            }
            else
            {
                HENKA_TEST_ASSERT(hypot(state.linear_velocity.x,state.linear_velocity.z)<1.5);
                HENKA_TEST_ASSERT(isfinite(state.angular_velocity.x) && isfinite(state.angular_velocity.z));
            }
            size_t count=0;
            HENKA_TEST_ASSERT(henka_physics_world_get_contacts(w,&count)!=NULL && count==1U);
            HENKA_TEST_ASSERT(henka_test_count_pair_events(w,HENKA_PHYSICS_EVENT_COLLISION_ENTER,ground,body)==1U);
            henka_physics_world_destroy(w);
        }
}

/* Separated feet share the parent's inertia. Supporting either one
 * alone creates a spurious torque on a symmetric vertical impact. */
static void henka_test_physics_global_contact_convergence(void)
{
    for (unsigned order=0;order<2U;++order)
    {
        henka_physics_world* w=NULL;
        henka_physics_body_id floor,boxes[2];
        HENKA_TEST_ASSERT(henka_physics_world_create(&w)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_set_gravity(w,(henka_vec3){0,0,0})==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_set_fixed_timestep(w,0.025f)==HENKA_SUCCESS);
        henka_physics_body_desc desc=henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC,
            henka_physics_collider_plane((henka_vec3){0,1,0},0),(henka_vec3){0,0,0});
        desc.material=(henka_physics_material){0,0.8f,0.6f,0,0};
        HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&floor)==HENKA_SUCCESS);
        for (unsigned i=0;i<2U;++i)
        {
            const unsigned index=order?1U-i:i;
            desc=henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC,
                henka_physics_collider_oriented_box((henka_vec3){0.5f,0.5f,0.5f}),
                (henka_vec3){0,0.5f+(float)index,0});
            desc.material=(henka_physics_material){0,0.8f,0.6f,0,0};
            if (index) desc.linear_velocity=(henka_vec3){0.2f,-2,0.1f};
            HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&boxes[index])==HENKA_SUCCESS);
        }
        HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
        for (unsigned i=0;i<2U;++i)
        {
            henka_physics_body_state state;
            HENKA_TEST_ASSERT(henka_physics_body_get_state(w,boxes[i],&state)==HENKA_SUCCESS);
            HENKA_TEST_ASSERT(fabsf(state.linear_velocity.y)<0.15f);
            HENKA_TEST_ASSERT(hypot(state.linear_velocity.x,state.linear_velocity.z)<0.18);
            HENKA_TEST_ASSERT(henka_vec3_length(state.angular_velocity)<0.25f);
        }
        size_t count=0;
        HENKA_TEST_ASSERT(henka_physics_world_get_contacts(w,&count)!=NULL && count==2U);
        HENKA_TEST_ASSERT(henka_test_count_pair_events(w,HENKA_PHYSICS_EVENT_COLLISION_ENTER,floor,boxes[0])==1U);
        HENKA_TEST_ASSERT(henka_test_count_pair_events(w,HENKA_PHYSICS_EVENT_COLLISION_ENTER,boxes[0],boxes[1])==1U);
        henka_physics_world_destroy(w);
    }
}

static void henka_test_physics_contact_warm_start(void)
{
    henka_physics_world* w=NULL;
    henka_physics_body_id floor,box;
    HENKA_TEST_ASSERT(henka_physics_world_create(&w)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(w,(henka_vec3){0,-10,0})==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_fixed_timestep(w,0.01f)==HENKA_SUCCESS);
    henka_physics_body_desc desc=henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC,
        henka_physics_collider_plane((henka_vec3){0,1,0},0),(henka_vec3){0,0,0});
    desc.material=(henka_physics_material){0,0.8f,0.6f,0,0};
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&floor)==HENKA_SUCCESS);
    desc=henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC,
        henka_physics_collider_oriented_box((henka_vec3){0.5f,0.5f,0.5f}),(henka_vec3){0,0.5f,0});
    desc.material=(henka_physics_material){0,0.8f,0.6f,0,0};
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&box)==HENKA_SUCCESS);
    henka_physics_contact_solver_stats stats=henka_physics_world_get_contact_solver_stats(w);
    HENKA_TEST_ASSERT(stats.contact_rows==0U && stats.iterations==0U);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
    stats=henka_physics_world_get_contact_solver_stats(w);
    HENKA_TEST_ASSERT(stats.solid_pairs==1U && stats.contact_rows==4U &&
        stats.warm_started_rows==0U && stats.iterations==16U);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
    stats=henka_physics_world_get_contact_solver_stats(w);
    HENKA_TEST_ASSERT(stats.warm_started_rows>0U && stats.warm_started_rows<=stats.contact_rows);
    HENKA_TEST_ASSERT(henka_physics_body_set_material(w,box,desc.material)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
    stats=henka_physics_world_get_contact_solver_stats(w);
    HENKA_TEST_ASSERT(stats.warm_started_rows==0U);
    HENKA_TEST_ASSERT(henka_physics_world_reset(w)==HENKA_SUCCESS);
    stats=henka_physics_world_get_contact_solver_stats(w);
    HENKA_TEST_ASSERT(stats.contact_rows==0U && stats.warm_started_rows==0U);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_get_contact_solver_stats(w).warm_started_rows==0U);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
    stats=henka_physics_world_get_contact_solver_stats(w);
    HENKA_TEST_ASSERT(stats.warm_started_rows>0U);
    /* Inject allocation failure after a successful cached tick. */
    desc.transform.position=(henka_vec3){10,10,10};
    for (size_t i=0;i<24U;++i)
    {
        henka_physics_body_id extra;
        HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&extra)==HENKA_SUCCESS);
    }
    henka_memory_test_fail_larger_than(128U*1024U);
    const henka_result failed=henka_physics_world_step_fixed(w);
    henka_memory_test_disable_failures();
    HENKA_TEST_ASSERT(failed==HENKA_ERROR_OUT_OF_MEMORY);
    const henka_physics_contact_solver_stats after=henka_physics_world_get_contact_solver_stats(w);
    HENKA_TEST_ASSERT(after.solid_pairs==stats.solid_pairs &&
        after.manifold_groups==stats.manifold_groups && after.contact_rows==stats.contact_rows &&
        after.warm_started_rows==stats.warm_started_rows &&
        after.iterations==stats.iterations);
    henka_physics_world_destroy(w);
}

/* A modest dense scene grows the world-owned solver workspace past its old
 * ceiling, rejects an injected workspace allocation failure atomically,
 * and reuses the grown storage on the next 276-pair step. */
static void henka_test_physics_global_contact_capacity(void)
{
    henka_physics_world* w=NULL;
    henka_physics_body_id ids[24];
    henka_physics_body_state initial[24];
    henka_physics_body_state state;
    henka_result result;
    size_t allocation_baseline=henka_memory_get_allocation_count();
    size_t allocations_before_failure;
    size_t count=0U;
    HENKA_TEST_ASSERT(henka_physics_world_create(&w)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(w,(henka_vec3){0,0,0})==HENKA_SUCCESS);
    henka_physics_body_desc desc=henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC,
        henka_physics_collider_oriented_box((henka_vec3){0.5f,0.5f,0.5f}),(henka_vec3){0,0,0});
    desc.material=(henka_physics_material){0,0,0,0,0};
    desc.linear_velocity.x=1;
    for (size_t i=0;i<24U;++i)
    {
        HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&ids[i])==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_body_get_state(w,ids[i],&initial[i])==HENKA_SUCCESS);
    }

    /* For this fixture, the growing global-pair workspace is the only
     * per-step allocation larger than 128 KiB. Its injected failure must
     * leave all authoritative body, contact, and event state untouched. */
    allocations_before_failure=henka_memory_get_allocation_count();
    henka_memory_test_fail_larger_than(128U*1024U);
    result=henka_physics_world_step_fixed(w);
    henka_memory_test_disable_failures();
    HENKA_TEST_ASSERT(result==HENKA_ERROR_OUT_OF_MEMORY);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count()==allocations_before_failure);
    for (size_t i=0;i<24U;++i)
    {
        HENKA_TEST_ASSERT(henka_physics_body_get_state(w,ids[i],&state)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(state.id==initial[i].id);
        HENKA_TEST_ASSERT(state.type==initial[i].type);
        HENKA_TEST_ASSERT(memcmp(&state.transform,&initial[i].transform,
            sizeof(state.transform))==0);
        HENKA_TEST_ASSERT(memcmp(&state.initial_transform,&initial[i].initial_transform,
            sizeof(state.initial_transform))==0);
        HENKA_TEST_ASSERT(state.mass==initial[i].mass);
        HENKA_TEST_ASSERT(memcmp(&state.linear_velocity,&initial[i].linear_velocity,
            sizeof(state.linear_velocity))==0);
        HENKA_TEST_ASSERT(memcmp(&state.angular_velocity,&initial[i].angular_velocity,
            sizeof(state.angular_velocity))==0);
        HENKA_TEST_ASSERT(state.colliding==initial[i].colliding);
        HENKA_TEST_ASSERT(state.grounded==initial[i].grounded);
    }
    (void)henka_physics_world_get_contacts(w,&count);
    HENKA_TEST_ASSERT(count==0U);
    (void)henka_physics_world_get_events(w,&count);
    HENKA_TEST_ASSERT(count==0U);

    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
    for (size_t i=0;i<24U;++i)
    {
        HENKA_TEST_ASSERT(henka_physics_body_get_state(w,ids[i],&state)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_test_physics_float_is_finite(state.transform.position.x));
        HENKA_TEST_ASSERT(henka_test_physics_float_is_finite(state.transform.position.y));
        HENKA_TEST_ASSERT(henka_test_physics_float_is_finite(state.transform.position.z));
        HENKA_TEST_ASSERT(henka_test_physics_float_is_finite(state.linear_velocity.x));
        HENKA_TEST_ASSERT(state.colliding);
    }
    HENKA_TEST_ASSERT(henka_physics_world_get_contacts(w,&count)!=NULL);
    HENKA_TEST_ASSERT(count==276U);

    /* Recreate the same dense contact set through the public body transform
     * path. A second large-allocation fault must not fire: the solver uses
     * the scratch capacity established by the preceding successful step. */
    for (size_t i=0;i<24U;++i)
        HENKA_TEST_ASSERT(henka_physics_body_set_transform(
            w,ids[i],desc.transform,true)==HENKA_SUCCESS);
    henka_memory_test_fail_larger_than(128U*1024U);
    result=henka_physics_world_step_fixed(w);
    henka_memory_test_disable_failures();
    HENKA_TEST_ASSERT(result==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_get_contacts(w,&count)!=NULL);
    HENKA_TEST_ASSERT(count==276U);

    henka_physics_world_destroy(w);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count()==allocation_baseline);
}

/* Continuous collision traversal grows with the world's actual body capacity.
 * A failed first workspace allocation must leave the live world unchanged,
 * and a later step must reuse the successfully published storage. */
static void henka_test_physics_ccd_traversal_capacity(void)
{
    enum { BODY_COUNT=257 };
    henka_physics_world* w=NULL;
    henka_physics_body_id ids[BODY_COUNT];
    henka_physics_body_state initial[BODY_COUNT];
    henka_physics_body_state state;
    const size_t allocation_baseline=henka_memory_get_allocation_count();
    size_t allocations_before_failure=0U;
    size_t count=0U;

    HENKA_TEST_ASSERT(henka_physics_world_create(&w)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(w,(henka_vec3){0,0,0})==HENKA_SUCCESS);
    for (size_t i=0U;i<BODY_COUNT;++i)
    {
        henka_physics_body_desc desc=henka_test_physics_body(
            HENKA_PHYSICS_BODY_STATIC,
            henka_physics_collider_sphere(0.25f),
            (henka_vec3){(float)i*3.0f,0,0});
        const henka_result create_result=henka_physics_body_create(w,&desc,&ids[i]);
        if (create_result!=HENKA_SUCCESS)
        {
            henka_physics_world_destroy(w);
            HENKA_TEST_ASSERT(create_result==HENKA_SUCCESS);
            return;
        }
        const henka_result state_result=henka_physics_body_get_state(w,ids[i],&initial[i]);
        if (state_result!=HENKA_SUCCESS)
        {
            henka_physics_world_destroy(w);
            HENKA_TEST_ASSERT(state_result==HENKA_SUCCESS);
            return;
        }
        if (i==0U)
        {
            const henka_result enable_result=henka_physics_world_set_continuous_collision(w,true);
            if (enable_result!=HENKA_SUCCESS)
            {
                henka_physics_world_destroy(w);
                HENKA_TEST_ASSERT(enable_result==HENKA_SUCCESS);
                return;
            }
        }
    }
    HENKA_TEST_ASSERT(henka_physics_world_get_body_count(w)==BODY_COUNT);
    HENKA_TEST_ASSERT(henka_physics_world_set_continuous_collision(w,false)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_continuous_collision(w,true)==HENKA_SUCCESS);
    allocations_before_failure=henka_memory_get_allocation_count();

    /* Candidate body copy is the first allocation; the CCD traversal buffer
     * is the next. Fail that growth and compare the complete public body
     * state plus contact/event collections before allowing a retry. */
    henka_memory_test_fail_after(1U);
    const henka_result failed_step=henka_physics_world_step_fixed(w);
    henka_memory_test_disable_failures();
    HENKA_TEST_ASSERT(failed_step==HENKA_ERROR_OUT_OF_MEMORY);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count()==allocations_before_failure);
    for (size_t i=0U;i<BODY_COUNT;++i)
    {
        HENKA_TEST_ASSERT(henka_physics_body_get_state(w,ids[i],&state)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(memcmp(&state,&initial[i],sizeof(state))==0);
    }
    (void)henka_physics_world_get_contacts(w,&count);
    HENKA_TEST_ASSERT(count==0U);
    (void)henka_physics_world_get_events(w,&count);
    HENKA_TEST_ASSERT(count==0U);

    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(w,ids[BODY_COUNT-1U],&state)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(state.id==initial[BODY_COUNT-1U].id);
    HENKA_TEST_ASSERT(memcmp(&state.transform,&initial[BODY_COUNT-1U].transform,
        sizeof(state.transform))==0);

    /* After one successful growth, only the candidate body copy is needed on
     * this empty-contact step. A second allocation would be the old per-step
     * traversal allocation and must fail this reuse check. */
    henka_memory_test_fail_after(1U);
    const henka_result reused_step=henka_physics_world_step_fixed(w);
    henka_memory_test_disable_failures();
    HENKA_TEST_ASSERT(reused_step==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(w,ids[BODY_COUNT-1U],&state)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(state.id==initial[BODY_COUNT-1U].id);

    henka_physics_world_destroy(w);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count()==allocation_baseline);
}

/* A triangulated floor and optional perpendicular wall belong to one
 * static mesh. Clip each actual triangle and solve all witnessed normals. */
static void henka_test_physics_mesh_face_groups(void)
{
    const henka_vec3 vertices[]={{-3,0,-3},{3,0,-3},{3,0,3},{-3,0,3},
        {0,-3,-3},{0,3,-3},{0,3,3},{0,-3,3}};
    const uint32_t indices[]={0,1,2,0,2,3,4,5,6,4,6,7};
    for (unsigned corner=0;corner<2U;++corner)
        for (unsigned order=0;order<2U;++order)
        {
            henka_physics_world* w=NULL;
            henka_physics_body_id mesh,box;
            henka_physics_body_state state;
            HENKA_TEST_ASSERT(henka_physics_world_create(&w)==HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_physics_world_set_gravity(w,(henka_vec3){0,0,0})==HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_physics_world_set_fixed_timestep(w,0.05f)==HENKA_SUCCESS);
            henka_physics_body_desc fixed=henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC,
                henka_physics_collider_triangle_mesh(vertices,corner?8U:4U,indices,corner?12U:6U),
                (henka_vec3){0,0,0});
            fixed.material=(henka_physics_material){0,0,0,0,0};
            henka_physics_body_desc moving=henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC,
                henka_physics_collider_oriented_box((henka_vec3){0.5f,0.5f,0.5f}),
                (henka_vec3){corner?0.6f:0,0.6f,0});
            if (!corner) moving.transform.rotation=henka_quat_from_axis_angle((henka_vec3){0,1,0},0.3f);
            moving.material=(henka_physics_material){0,0,0,0,0};
            moving.linear_velocity=(henka_vec3){corner?-4.0f:0.0f,-4.0f,0.0f};
            if (order)
            {
                HENKA_TEST_ASSERT(henka_physics_body_create(w,&moving,&box)==HENKA_SUCCESS);
                HENKA_TEST_ASSERT(henka_physics_body_create(w,&fixed,&mesh)==HENKA_SUCCESS);
            }
            else
            {
                HENKA_TEST_ASSERT(henka_physics_body_create(w,&fixed,&mesh)==HENKA_SUCCESS);
                HENKA_TEST_ASSERT(henka_physics_body_create(w,&moving,&box)==HENKA_SUCCESS);
            }
            HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_physics_body_get_state(w,box,&state)==HENKA_SUCCESS);
            HENKA_TEST_ASSERT(state.grounded && fabsf(state.linear_velocity.y)<0.15f);
            HENKA_TEST_ASSERT(fabsf(state.linear_velocity.x)<0.15f);
            HENKA_TEST_ASSERT(henka_vec3_length(state.angular_velocity)<0.3f);
            const henka_physics_contact_solver_stats stats=henka_physics_world_get_contact_solver_stats(w);
            HENKA_TEST_ASSERT(stats.solid_pairs==1U && stats.manifold_groups==(corner?2U:1U));
            HENKA_TEST_ASSERT(stats.contact_rows>=(corner?8U:4U));
            HENKA_TEST_ASSERT(henka_test_count_pair_events(w,HENKA_PHYSICS_EVENT_COLLISION_ENTER,mesh,box)==1U);
            henka_physics_world_destroy(w);
        }
}

/* Two symmetric sphere children straddle an indexed diagonal.
 * A complete coplanar floor must not add an artificial edge normal;
 * removing the neighboring triangle exposes a genuine boundary. */
static void henka_test_physics_mesh_sphere_seam(void)
{
    const henka_vec3 vertices[]={{-3,0,-3},{3,0,-3},{3,0,3},{-3,0,3}};
    const uint32_t indices[]={0,1,2,0,2,3};
    for (unsigned complete=0;complete<2U;++complete)
    {
        henka_physics_world* w=NULL;
        henka_physics_body_id mesh,body;
        HENKA_TEST_ASSERT(henka_physics_world_create(&w)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_set_gravity(w,(henka_vec3){0,0,0})==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_set_fixed_timestep(w,0.01f)==HENKA_SUCCESS);
        henka_physics_body_desc desc=henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC,
            henka_physics_collider_triangle_mesh(vertices,4U,indices,complete?6U:3U),
            (henka_vec3){0,0,0});
        desc.material=(henka_physics_material){0,0,0,0,0};
        HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&mesh)==HENKA_SUCCESS);
        henka_physics_compound_part parts[2]={0};
        for (size_t i=0;i<2U;++i)
        {
            const float sign=i?1.0f:-1.0f;
            parts[i].shape=HENKA_PHYSICS_SHAPE_SPHERE;
            parts[i].radius=0.25f;parts[i].rotation=henka_quat_identity();
            parts[i].position=(henka_vec3){0.6f*sign,0,0.5f*sign};
        }
        henka_physics_collider_desc compound;
        HENKA_TEST_ASSERT(henka_physics_collider_compound(parts,2,&compound)==HENKA_SUCCESS);
        desc=henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC,compound,(henka_vec3){0,0.23f,0});
        desc.material=(henka_physics_material){0,0,0,0,0};
        desc.linear_velocity.y=-1;
        HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&body)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
        const henka_physics_contact_solver_stats stats=henka_physics_world_get_contact_solver_stats(w);
        HENKA_TEST_ASSERT(stats.solid_pairs==1U && stats.manifold_groups==(complete?1U:2U));
        HENKA_TEST_ASSERT(stats.contact_rows==2U);
        if (complete)
        {
            henka_physics_body_state state;
            HENKA_TEST_ASSERT(henka_physics_body_get_state(w,body,&state)==HENKA_SUCCESS);
            HENKA_TEST_ASSERT(fabsf(state.linear_velocity.x)<0.001f && fabsf(state.linear_velocity.z)<0.001f);
            HENKA_TEST_ASSERT(fabsf(state.linear_velocity.y)<0.05f);
        }
        HENKA_TEST_ASSERT(henka_test_count_pair_events(w,HENKA_PHYSICS_EVENT_COLLISION_ENTER,mesh,body)==1U);
        henka_physics_world_destroy(w);
    }
}

static void henka_test_physics_mesh_manifold_gap(void)
{
    /* The two strips leave an actual two-unit open gap. */
    const henka_vec3 vertices[]={{-3,0,-2},{-1,0,-2},{-1,0,2},{-3,0,2},
        {1,0,-2},{3,0,-2},{3,0,2},{1,0,2}};
    const uint32_t indices[]={0,1,2,0,2,3,4,5,6,4,6,7};
    henka_physics_world* w=NULL;
    henka_physics_body_id mesh,body;
    henka_physics_body_state state;
    HENKA_TEST_ASSERT(henka_physics_world_create(&w)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(w,(henka_vec3){0,0,0})==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_fixed_timestep(w,0.1f)==HENKA_SUCCESS);
    henka_physics_body_desc desc=henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC,
        henka_physics_collider_triangle_mesh(vertices,8,indices,12),(henka_vec3){0,0,0});
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&mesh)==HENKA_SUCCESS);
    desc=henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC,
        henka_physics_collider_oriented_box((henka_vec3){0.25f,0.25f,0.25f}),(henka_vec3){0,0.2f,0});
    desc.material=(henka_physics_material){0,0,0,0,0};desc.linear_velocity.y=-4;
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&body)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(w,body,&state)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.transform.position.y,-0.2f,0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.linear_velocity.y,-4,0.0001f);
    HENKA_TEST_ASSERT(henka_physics_world_get_contact_solver_stats(w).solid_pairs==0U);
    henka_physics_world_destroy(w);
}

/* Two separate sphere children contact perpendicular faces of the
 * same static box. Neither contact may disappear just because the
 * other was selected as the representative pair witness. */
static void henka_test_physics_compound_normal_groups(void)
{
    for (unsigned order=0;order<2U;++order)
    {
        henka_physics_world* w=NULL;
        henka_physics_body_id obstacle,body;
        henka_physics_body_state state;
        HENKA_TEST_ASSERT(henka_physics_world_create(&w)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_set_gravity(w,(henka_vec3){0,0,0})==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_set_fixed_timestep(w,0.01f)==HENKA_SUCCESS);
        henka_physics_compound_part parts[2]={0};
        for (size_t i=0;i<2U;++i)
        {
            parts[i].shape=HENKA_PHYSICS_SHAPE_SPHERE;
            parts[i].radius=0.25f;parts[i].rotation=henka_quat_identity();
            const float sign=(i==order)?1.0f:-1.0f;
            parts[i].position=(henka_vec3){0.62f*sign,-0.62f*sign,0};
        }
        henka_physics_collider_desc compound;
        HENKA_TEST_ASSERT(henka_physics_collider_compound(parts,2,&compound)==HENKA_SUCCESS);
        henka_physics_body_desc fixed=henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC,
            henka_physics_collider_oriented_box((henka_vec3){1,1,1}),(henka_vec3){0,0,0});
        fixed.material=(henka_physics_material){0,0,0,0,0};
        henka_physics_body_desc moving=henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC,
            compound,(henka_vec3){0.62f,0.62f,0});
        moving.material=(henka_physics_material){0,0,0,0,0};
        moving.linear_velocity=(henka_vec3){-1,-1,0};
        if (order)
        {
            HENKA_TEST_ASSERT(henka_physics_body_create(w,&moving,&body)==HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_physics_body_create(w,&fixed,&obstacle)==HENKA_SUCCESS);
        }
        else
        {
            HENKA_TEST_ASSERT(henka_physics_body_create(w,&fixed,&obstacle)==HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_physics_body_create(w,&moving,&body)==HENKA_SUCCESS);
        }
        HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_body_get_state(w,body,&state)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(state.grounded);
        HENKA_TEST_ASSERT(fabsf(state.linear_velocity.x)<0.05f && fabsf(state.linear_velocity.y)<0.05f);
        HENKA_TEST_ASSERT(fabsf(state.angular_velocity.z)<0.1f);
        const henka_physics_contact_solver_stats stats=henka_physics_world_get_contact_solver_stats(w);
        HENKA_TEST_ASSERT(stats.solid_pairs==1U && stats.manifold_groups==2U && stats.contact_rows==2U);
        size_t count=0;
        HENKA_TEST_ASSERT(henka_physics_world_get_contacts(w,&count)!=NULL && count==1U);
        HENKA_TEST_ASSERT(henka_test_count_pair_events(w,HENKA_PHYSICS_EVENT_COLLISION_ENTER,obstacle,body)==1U);
        henka_physics_world_destroy(w);
    }
}

static void henka_test_physics_compound_support_patch(void)
{
    for (unsigned shape=0;shape<2;++shape)
        for (unsigned surface=0;surface<2;++surface)
        {
            henka_physics_world* w=NULL;
            henka_physics_body_id ground,body;
            henka_physics_body_state state;
            HENKA_TEST_ASSERT(henka_physics_world_create(&w)==HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_physics_world_set_gravity(w,(henka_vec3){0,0,0})==HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_physics_world_set_fixed_timestep(w,0.05f)==HENKA_SUCCESS);
            henka_physics_body_desc desc=henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC,
                surface?henka_physics_collider_oriented_box((henka_vec3){4,0.5f,4}):
                    henka_physics_collider_plane((henka_vec3){0,1,0},0),
                (henka_vec3){0,surface?-0.5f:0,0});
            desc.material=(henka_physics_material){0,0,0,0,0};
            HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&ground)==HENKA_SUCCESS);
            henka_physics_compound_part parts[2]={0};
            for (size_t i=0;i<2;++i)
            {
                parts[i].shape=shape?HENKA_PHYSICS_SHAPE_ORIENTED_BOX:HENKA_PHYSICS_SHAPE_SPHERE;
                parts[i].position.x=i?1.5f:-1.5f;
                parts[i].rotation=henka_quat_identity();
                parts[i].radius=0.5f;
                parts[i].half_extents=(henka_vec3){0.5f,0.5f,0.5f};
            }
            henka_physics_collider_desc collider;
            HENKA_TEST_ASSERT(henka_physics_collider_compound(parts,2,&collider)==HENKA_SUCCESS);
            desc=henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC,collider,(henka_vec3){0,0.65f,0});
            desc.linear_velocity.y=-4;
            desc.material=(henka_physics_material){0,0,0,0,0};
            HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&body)==HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_physics_body_get_state(w,body,&state)==HENKA_SUCCESS);
            HENKA_TEST_ASSERT(state.grounded && fabsf(state.linear_velocity.y)<0.04f);
            HENKA_TEST_ASSERT(fabsf(state.angular_velocity.x)<0.04f && fabsf(state.angular_velocity.z)<0.04f);
            HENKA_TEST_ASSERT(henka_test_count_pair_events(w,HENKA_PHYSICS_EVENT_COLLISION_ENTER,ground,body)==1U);
            size_t count=0;
            HENKA_TEST_ASSERT(henka_physics_world_get_contacts(w,&count)!=NULL && count==1U);
            henka_physics_world_destroy(w);
        }
}

static void henka_test_physics_compound(void)
{
    henka_physics_compound_part parts[2]={0};
    for (size_t i=0;i<2U;++i)
    {
        parts[i].shape=HENKA_PHYSICS_SHAPE_SPHERE;
        parts[i].rotation=henka_quat_identity();parts[i].radius=0.5f;
        parts[i].position.x=i?2.0f:-2.0f;
    }
    henka_physics_collider_desc collider;
    HENKA_TEST_ASSERT(henka_physics_collider_compound(parts,2,&collider)==HENKA_SUCCESS);
    const henka_physics_collider_desc saved=collider;
    parts[0].position.x=-1;
    HENKA_TEST_ASSERT(henka_physics_collider_compound(parts,2,&collider)==HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(memcmp(&collider,&saved,sizeof(saved))==0);
    /* The descriptor and live body own their value copies, not the
     * caller's mutated array. */
    henka_physics_world* w=NULL;
    henka_physics_body_id compound,ball;
    HENKA_TEST_ASSERT(henka_physics_world_create(&w)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(w,(henka_vec3){0,0,0})==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_fixed_timestep(w,0.1f)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_continuous_collision(w,true)==HENKA_SUCCESS);
    henka_physics_body_desc desc=henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC,collider,(henka_vec3){0,0,0});
    desc.material=(henka_physics_material){0,0,0,0,0};
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&compound)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_get_debug_shape_count(w)==2);
    henka_physics_debug_shape debug;
    HENKA_TEST_ASSERT(henka_physics_world_get_debug_shape(w,1,&debug)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(debug.body==compound && debug.collider.shape==HENKA_PHYSICS_SHAPE_SPHERE &&
        debug.transform.position.x==2);
    henka_physics_raycast_hit ray;
    HENKA_TEST_ASSERT(henka_physics_world_raycast(w,(henka_ray){{0,0,-5},{0,0,1}},10,1,&ray)==HENKA_SUCCESS && !ray.hit);
    HENKA_TEST_ASSERT(henka_physics_world_raycast(w,(henka_ray){{2,0,-5},{0,0,1}},10,1,&ray)==HENKA_SUCCESS &&
        ray.hit && ray.body==compound && fabsf(ray.distance-4.5f)<0.0001f);
    desc=henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC,henka_physics_collider_sphere(0.25f),
        (henka_vec3){0,0,-5});
    desc.material=(henka_physics_material){0,0,0,0,0};desc.linear_velocity.z=100;
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&ball)==HENKA_SUCCESS);
    henka_physics_sweep_hit hit;
    HENKA_TEST_ASSERT(henka_physics_world_sweep_body(w,ball,(henka_vec3){0,0,10},false,&hit)==HENKA_SUCCESS && !hit.hit);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
    henka_physics_body_state state;
    HENKA_TEST_ASSERT(henka_physics_body_get_state(w,ball,&state)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.transform.position.z,5,0.0001f);
    henka_transform move=henka_transform_identity();move.position=(henka_vec3){2,0,-5};
    HENKA_TEST_ASSERT(henka_physics_body_set_transform(w,ball,move,true)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_set_linear_velocity(w,ball,(henka_vec3){0,0,100})==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_sweep_body(w,ball,(henka_vec3){0,0,10},false,&hit)==HENKA_SUCCESS &&
        hit.hit && hit.body==compound && fabs(hit.fraction-0.425)<1e-6);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(w,ball,&state)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.transform.position.z,-0.75f,0.0002f);
    HENKA_TEST_ASSERT(henka_test_count_pair_events(w,HENKA_PHYSICS_EVENT_COLLISION_ENTER,compound,ball)==1);
    HENKA_TEST_ASSERT(henka_physics_body_destroy(w,ball)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_set_type(w,compound,HENKA_PHYSICS_BODY_DYNAMIC)==HENKA_SUCCESS);
    /* Unit mass distributed between two radius .5 spheres at +/-2.
     * Ixx=.1, Izz=4.1, so torque 4.1 about Z for .1 sec gives .1 rad/s. */
    HENKA_TEST_ASSERT(henka_physics_body_apply_torque(w,compound,(henka_vec3){0,0,4.1f})==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(w,compound,&state)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.angular_velocity.z,0.1f,0.00001f);
    move=state.transform;move.scale=(henka_vec3){1,2,1};
    HENKA_TEST_ASSERT(henka_physics_body_set_transform(w,compound,move,false)!=HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(w,compound,&state)==HENKA_SUCCESS &&
        state.transform.scale.y==1);
    henka_physics_world_destroy(w);
}

static void henka_test_physics_compound_mixed(void)
{
    henka_physics_world* w=NULL;
    henka_physics_body_id first,second;
    henka_physics_compound_part parts[2]={0};
    parts[0].shape=parts[1].shape=HENKA_PHYSICS_SHAPE_ORIENTED_BOX;
    parts[0].rotation=parts[1].rotation=henka_quat_from_axis_angle((henka_vec3){0,1,0},0.785398163f);
    parts[0].position.x=-2;parts[1].position.x=2;
    parts[0].half_extents=parts[1].half_extents=(henka_vec3){0.5f,0.5f,0.5f};
    henka_physics_collider_desc collider;
    HENKA_TEST_ASSERT(henka_physics_collider_compound(parts,2,&collider)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_create(&w)==HENKA_SUCCESS);
    henka_physics_body_desc d=henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC,collider,(henka_vec3){0,0,0});
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&d,&first)==HENKA_SUCCESS);
    d.type=HENKA_PHYSICS_BODY_KINEMATIC;d.transform.position.z=-5;
    d.transform.rotation=henka_quat_from_axis_angle((henka_vec3){0,1,0},1.57079632679f);
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&d,&second)==HENKA_SUCCESS);
    henka_physics_sweep_hit hit;
    HENKA_TEST_ASSERT(henka_physics_body_sweep_against(w,second,first,(henka_vec3){0,0,10},false,&hit)==HENKA_SUCCESS && !hit.hit);
    d.transform.position.x=2;
    HENKA_TEST_ASSERT(henka_physics_body_set_transform(w,second,d.transform,true)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_sweep_against(w,second,first,(henka_vec3){0,0,10},false,&hit)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(hit.hit && hit.body==first && hit.fraction>0 && hit.fraction<0.3);
    henka_physics_world_destroy(w);
}

static void henka_test_physics_angular_sweep(void)
{
    henka_physics_world* w=NULL;
    henka_physics_body_id rod,obstacle;
    HENKA_TEST_ASSERT(henka_physics_world_create(&w)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!henka_physics_world_get_angular_collision(w));
    HENKA_TEST_ASSERT(henka_physics_world_set_angular_collision(w,true)==HENKA_ERROR_INVALID_STATE);
    HENKA_TEST_ASSERT(henka_physics_world_set_continuous_collision(w,true)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_angular_collision(w,true)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(w,(henka_vec3){0,0,0})==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_fixed_timestep(w,0.1f)==HENKA_SUCCESS);
    henka_physics_body_desc desc=henka_test_physics_body(HENKA_PHYSICS_BODY_KINEMATIC,
        henka_physics_collider_oriented_box((henka_vec3){2,0.1f,0.1f}),(henka_vec3){0,0,0});
    desc.material=(henka_physics_material){0,0,0,0,0};
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&rod)==HENKA_SUCCESS);
    desc=henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC,henka_physics_collider_sphere(0.1f),
        (henka_vec3){0,1.5f,0});
    desc.collider.is_trigger=true;
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&obstacle)==HENKA_SUCCESS);
    const henka_vec3 zero={0,0,0},half_turn={0,0,3.14159265358979323846f};
    henka_physics_sweep_hit hit;
    HENKA_TEST_ASSERT(henka_physics_body_sweep_motion_against(w,rod,obstacle,zero,half_turn,false,&hit)==HENKA_SUCCESS && !hit.hit);
    HENKA_TEST_ASSERT(henka_physics_body_sweep_motion_against(w,rod,obstacle,zero,half_turn,true,&hit)==HENKA_SUCCESS);
    const double expected=acos(0.2/1.5)/3.14159265358979323846;
    HENKA_TEST_ASSERT(hit.hit && hit.body==obstacle && fabs(hit.fraction-expected)<0.0002);
    HENKA_TEST_ASSERT(henka_physics_body_sweep_against(w,rod,obstacle,zero,true,&hit)==HENKA_SUCCESS && !hit.hit);
    HENKA_TEST_ASSERT(henka_physics_body_set_angular_velocity(w,rod,(henka_vec3){0,0,31.41592653589793f})==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_count_pair_events(w,HENKA_PHYSICS_EVENT_TRIGGER_ENTER,rod,obstacle)==1);
    henka_physics_body_state state;
    HENKA_TEST_ASSERT(henka_physics_body_get_state(w,rod,&state)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(fabsf(state.transform.rotation.z),1,0.0001f);
    HENKA_TEST_ASSERT(henka_physics_body_set_angular_velocity(w,rod,zero)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_count_pair_events(w,HENKA_PHYSICS_EVENT_TRIGGER_EXIT,rod,obstacle)==1);
    HENKA_TEST_ASSERT(henka_physics_world_set_continuous_collision(w,false)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!henka_physics_world_get_angular_collision(w));
    henka_physics_world_destroy(w);
}

static void henka_test_physics_orbital_rotation(void)
{
    henka_physics_world* w=NULL;
    henka_scene* scene=NULL;
    henka_physics_body_id leaf,obstacle,trigger;
    const henka_vec3 pivot={0,0,0},quarter={0,1.5707963267948966f,0};
    HENKA_TEST_ASSERT(henka_physics_world_create(&w)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene)==HENKA_SUCCESS);
    const henka_entity entity=henka_scene_create_entity_named(scene,"Orbital leaf");
    HENKA_TEST_ASSERT(entity!=HENKA_INVALID_ENTITY);
    henka_physics_body_desc desc=henka_test_physics_body(HENKA_PHYSICS_BODY_KINEMATIC,
        henka_physics_collider_oriented_box((henka_vec3){.04f,.2f,.04f}),(henka_vec3){1,0,0});
    desc.linked_entity=entity;desc.linked_scene=scene;
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&leaf)==HENKA_SUCCESS);
    henka_physics_body_state before,after;
    henka_transform scene_before,scene_after;
    HENKA_TEST_ASSERT(henka_physics_body_get_state(w,leaf,&before)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_transform(scene,entity,&scene_before)==HENKA_SUCCESS);
    const uint64_t revision=henka_scene_get_render_revision(scene);
    desc=henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC,henka_physics_collider_sphere(.035f),
        (henka_vec3){.70710678f,0,-.70710678f});
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&obstacle)==HENKA_SUCCESS);
    henka_physics_sweep_hit hit={0};
    HENKA_TEST_ASSERT(henka_physics_body_sweep_motion_against(w,leaf,obstacle,
        (henka_vec3){-1,0,-1},quarter,false,&hit)==HENKA_SUCCESS&&!hit.hit);
    HENKA_TEST_ASSERT(henka_physics_body_try_rotate_about_point(w,leaf,pivot,quarter,&hit)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(hit.hit&&hit.body==obstacle&&hit.fraction>.4&&hit.fraction<.5);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(w,leaf,&after)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_transform(scene,entity,&scene_after)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(memcmp(&before.transform,&after.transform,sizeof(before.transform))==0);
    HENKA_TEST_ASSERT(memcmp(&scene_before,&scene_after,sizeof(scene_before))==0);
    HENKA_TEST_ASSERT(henka_scene_get_render_revision(scene)==revision);
    /* A trigger at the true arc and a solid on the chord are not blockers. */
    HENKA_TEST_ASSERT(henka_physics_body_destroy(w,obstacle)==HENKA_SUCCESS);
    desc.collider.is_trigger=true;
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&trigger)==HENKA_SUCCESS);
    desc.collider.is_trigger=false;desc.transform.position=(henka_vec3){.5f,0,-.5f};
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&obstacle)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_sweep_motion_against(w,leaf,obstacle,
        (henka_vec3){-1,0,-1},quarter,false,&hit)==HENKA_SUCCESS&&hit.hit);
    const henka_physics_sweep_hit sentinel=hit;
    HENKA_TEST_ASSERT(henka_physics_body_try_rotate_about_point(w,leaf,(henka_vec3){NAN,0,0},quarter,&hit)==HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(memcmp(&hit,&sentinel,sizeof(hit))==0);
    /* A valid clear cast cannot publish when the scene revision is exhausted. */
    scene->render_revision=UINT64_MAX;scene->content_revision=UINT64_MAX;
    HENKA_TEST_ASSERT(henka_physics_body_try_rotate_about_point(w,leaf,pivot,quarter,&hit)!=HENKA_SUCCESS);
    HENKA_TEST_ASSERT(memcmp(&hit,&sentinel,sizeof(hit))==0);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(w,leaf,&after)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(memcmp(&before.transform,&after.transform,sizeof(before.transform))==0);
    HENKA_TEST_ASSERT(henka_scene_get_entity_transform(scene,entity,&scene_after)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(memcmp(&scene_before,&scene_after,sizeof(scene_before))==0);
    scene->render_revision=revision;scene->content_revision=revision;
    HENKA_TEST_ASSERT(henka_physics_body_try_rotate_about_point(w,leaf,pivot,quarter,&hit)==HENKA_SUCCESS&&!hit.hit);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(w,leaf,&after)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_transform(scene,entity,&scene_after)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(after.transform.position.x,0,0.00001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(after.transform.position.z,-1,0.00001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(after.transform.rotation.y,.70710678f,0.00001f);
    HENKA_TEST_ASSERT(memcmp(&after.transform,&scene_after,sizeof(scene_after))==0);
    HENKA_TEST_ASSERT(memcmp(&before.initial_transform,&after.initial_transform,sizeof(before.initial_transform))==0);
    HENKA_TEST_ASSERT(henka_scene_get_render_revision(scene)>revision);
    henka_physics_world_destroy(w);henka_scene_destroy(scene);

    /* Full-sized centered hinged OBB, genuine capsule only in the moving arc. */
    HENKA_TEST_ASSERT(henka_physics_world_create(&w)==HENKA_SUCCESS);
    desc=henka_test_physics_body(HENKA_PHYSICS_BODY_KINEMATIC,
        henka_physics_collider_oriented_box((henka_vec3){.518f,1.04f,.039f}),
        (henka_vec3){0,1.25f,3.275f});
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&leaf)==HENKA_SUCCESS);
    desc=henka_test_physics_body(HENKA_PHYSICS_BODY_KINEMATIC,
        henka_physics_collider_capsule(.32f,.48f),(henka_vec3){.1f,1.04f,2.75f});
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&obstacle)==HENKA_SUCCESS);
    const henka_vec3 hinge={-.518f,1.25f,3.236f};
    HENKA_TEST_ASSERT(henka_physics_body_try_rotate_about_point(w,leaf,hinge,quarter,&hit)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(hit.hit&&hit.body==obstacle&&hit.fraction>0&&hit.fraction<1);
    HENKA_TEST_ASSERT(henka_physics_body_destroy(w,obstacle)==HENKA_SUCCESS);
    /* Non-reciprocal filters must not obstruct the same real path. */
    desc.collider.layer=2;desc.collider.mask=2;
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&obstacle)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_try_rotate_about_point(w,leaf,hinge,quarter,&hit)==HENKA_SUCCESS&&!hit.hit);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(w,leaf,&after)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(after.transform.position.x,-.479f,.00001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(after.transform.position.z,2.718f,.00001f);
    HENKA_TEST_ASSERT(henka_physics_body_set_angular_velocity(w,leaf,quarter)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_try_rotate_about_point(w,leaf,hinge,quarter,&hit)==HENKA_ERROR_INVALID_STATE);
    HENKA_TEST_ASSERT(henka_physics_body_try_rotate_about_point(w,obstacle,hinge,quarter,&hit)==HENKA_ERROR_INVALID_ARGUMENT);
    henka_physics_world_destroy(w);
}

static void henka_test_physics_orbit_near_jambs(void)
{
    /* A real narrow hinge-side clearance persists across the whole arc;
     * the far corner requires larger clearance than a center chord. */
    for(unsigned narrow=0;narrow<2;++narrow)
    {
        henka_physics_world* w=NULL;
        henka_physics_body_id leaf,left,right;
        HENKA_TEST_ASSERT(henka_physics_world_create(&w)==HENKA_SUCCESS);
        const float half=narrow?.5155f:.518f;
        const henka_vec3 pivot={-.518f,1.25f,3.236f},quarter={0,1.57079632679f,0};
        henka_physics_body_desc d=henka_test_physics_body(HENKA_PHYSICS_BODY_KINEMATIC,
            henka_physics_collider_oriented_box((henka_vec3){half,1.04f,.039f}),
            (henka_vec3){pivot.x+half,pivot.y,3.275f});
        HENKA_TEST_ASSERT(henka_physics_body_create(w,&d,&leaf)==HENKA_SUCCESS);
        d=henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC,
            henka_physics_collider_box((henka_vec3){.39f,1.3475f,.18f}),(henka_vec3){-.91f,1.5525f,3.16f});
        HENKA_TEST_ASSERT(henka_physics_body_create(w,&d,&left)==HENKA_SUCCESS);
        d.collider=henka_physics_collider_box((henka_vec3){.415f,1.3475f,.18f});
        d.transform.position=(henka_vec3){.935f,1.5525f,3.16f};
        HENKA_TEST_ASSERT(henka_physics_body_create(w,&d,&right)==HENKA_SUCCESS);
        henka_physics_sweep_hit hit;
        henka_physics_body_state before,after;
        HENKA_TEST_ASSERT(henka_physics_body_get_state(w,leaf,&before)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_body_sweep_rotate_about_point(w,leaf,pivot,quarter,&hit)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(narrow?!hit.hit:(hit.hit&&hit.body==right&&hit.fraction>0&&hit.fraction<.1));
        HENKA_TEST_ASSERT(henka_physics_body_get_state(w,leaf,&after)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(memcmp(&before.transform,&after.transform,sizeof(before.transform))==0);
        if(narrow)
        {
            for(unsigned tick=0;tick<60;++tick)
                HENKA_TEST_ASSERT(henka_physics_body_try_rotate_about_point(w,leaf,pivot,
                    (henka_vec3){0,quarter.y/60,0},&hit)==HENKA_SUCCESS&&!hit.hit);
            HENKA_TEST_ASSERT(henka_physics_body_get_state(w,leaf,&after)==HENKA_SUCCESS);
            HENKA_TEST_ASSERT_FLOAT_CLOSE(after.transform.position.x,-.479f,.0001f);
            HENKA_TEST_ASSERT_FLOAT_CLOSE(after.transform.position.z,2.7205f,.0001f);
        }
        henka_physics_world_destroy(w);
    }
}

static void henka_test_physics_angular_plane_invariant(void)
{
    henka_physics_world* w=NULL;
    henka_physics_body_id plane,box;
    henka_physics_body_state state;
    HENKA_TEST_ASSERT(henka_physics_world_create(&w)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_continuous_collision(w,true)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_angular_collision(w,true)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(w,(henka_vec3){0,0,0})==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_fixed_timestep(w,0.05f)==HENKA_SUCCESS);
    henka_physics_body_desc desc=henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC,
        henka_physics_collider_plane((henka_vec3){0,1,0},0),(henka_vec3){0,0,0});
    desc.material=(henka_physics_material){0,0,0,0,0};
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&plane)==HENKA_SUCCESS);
    desc=henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC,
        henka_physics_collider_oriented_box((henka_vec3){1,0.5f,2}),(henka_vec3){0,0.5f,0});
    desc.material=(henka_physics_material){0,0,0,0,0};
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&box)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_set_angular_velocity(w,box,(henka_vec3){0,1,0})==HENKA_SUCCESS);
    for (size_t i=0;i<20;++i)
        HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(w,box,&state)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.transform.position.y,0.5f,0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(state.angular_velocity.y,1,0.0001f);
    HENKA_TEST_ASSERT(state.grounded);
    HENKA_TEST_ASSERT(fabsf(state.transform.rotation.y)>0.45f);
    henka_physics_world_destroy(w);
}

static void henka_test_physics_angular_compound(void)
{
    henka_physics_world* w=NULL;
    henka_physics_body_id compound,obstacle;
    henka_physics_compound_part parts[2]={0};
    for (size_t i=0;i<2U;++i)
    {
        parts[i].shape=HENKA_PHYSICS_SHAPE_SPHERE;
        parts[i].radius=0.2f;parts[i].rotation=henka_quat_identity();
        parts[i].position.x=i?2.0f:-2.0f;
    }
    henka_physics_collider_desc collider;
    HENKA_TEST_ASSERT(henka_physics_collider_compound(parts,2,&collider)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_create(&w)==HENKA_SUCCESS);
    henka_physics_body_desc desc=henka_test_physics_body(HENKA_PHYSICS_BODY_KINEMATIC,collider,(henka_vec3){0,0,0});
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&compound)==HENKA_SUCCESS);
    desc=henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC,
        henka_physics_collider_sphere(0.2f),(henka_vec3){0,2,0});
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&obstacle)==HENKA_SUCCESS);
    const henka_vec3 rotation={0,0,3.14159265358979323846f};
    henka_physics_sweep_hit hit;
    HENKA_TEST_ASSERT(henka_physics_body_sweep_motion_against(w,compound,obstacle,(henka_vec3){0,0,0},rotation,false,&hit)==HENKA_SUCCESS);
    const double expected=(1.5707963267948966-2*asin(0.1))/3.14159265358979323846;
    HENKA_TEST_ASSERT(hit.hit && fabs(hit.fraction-expected)<0.0002);
    /* Simultaneous translation can move the entire rotational envelope
     * away from the obstacle; a hull of the endpoints is not used. */
    HENKA_TEST_ASSERT(henka_physics_body_sweep_motion_against(w,compound,obstacle,(henka_vec3){0,0,10},rotation,false,&hit)==HENKA_SUCCESS && !hit.hit);
    hit.body=123;hit.fraction=0.8;
    HENKA_TEST_ASSERT(henka_physics_body_sweep_motion_against(w,compound,obstacle,(henka_vec3){0,0,0},
        (henka_vec3){NAN,0,0},false,&hit)==HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(hit.body==123 && hit.fraction==0.8);
    henka_physics_world_destroy(w);
}

/* Both endpoint poses clear the terrain. The intermediate rotating
 * corner or offset sphere crosses the actual sampled bilinear surface. */
static void henka_test_physics_angular_heightfield(void)
{
    for (unsigned compound=0;compound<2;++compound)
    {
        henka_physics_world* w=NULL;
        henka_physics_body_id body,field;
        int32_t heights[]={0,0,0,0};
        HENKA_TEST_ASSERT(henka_physics_world_create(&w)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_set_gravity(w,(henka_vec3){0,0,0})==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_set_fixed_timestep(w,0.1f)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_set_continuous_collision(w,true)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_set_angular_collision(w,true)==HENKA_SUCCESS);
        henka_physics_body_desc desc=henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC,
            henka_physics_collider_heightfield(2,2,8,heights,(henka_vec3){-4,0,-4}),
            (henka_vec3){0,0,0});
        desc.collider.is_trigger=true;
        HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&field)==HENKA_SUCCESS);
        henka_physics_collider_desc collider=henka_physics_collider_oriented_box((henka_vec3){2,0.1f,0.1f});
        if (compound)
        {
            henka_physics_compound_part parts[2]={0};
            for (size_t i=0;i<2;++i)
            {
                parts[i].shape=HENKA_PHYSICS_SHAPE_SPHERE;
                parts[i].position.x=i?2.0f:-2.0f;
                parts[i].rotation=henka_quat_identity();
                parts[i].radius=0.2f;
            }
            HENKA_TEST_ASSERT(henka_physics_collider_compound(parts,2,&collider)==HENKA_SUCCESS);
        }
        desc=henka_test_physics_body(HENKA_PHYSICS_BODY_KINEMATIC,collider,(henka_vec3){0,1.5f,0});
        desc.material=(henka_physics_material){0,0,0,0,0};
        HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&body)==HENKA_SUCCESS);
        const henka_vec3 zero={0,0,0},rotation={0,0,3.14159265358979323846f};
        henka_physics_sweep_hit hit;
        HENKA_TEST_ASSERT(henka_physics_body_sweep_against(w,body,field,zero,true,&hit)==HENKA_SUCCESS && !hit.hit);
        HENKA_TEST_ASSERT(henka_physics_body_sweep_motion_against(w,body,field,zero,rotation,true,&hit)==HENKA_SUCCESS);
        const double theta=compound?asin(1.3/2):(asin(1.5/hypot(2,0.1))-atan2(0.1,2));
        HENKA_TEST_ASSERT(hit.hit && hit.body==field && hit.normal.y>0.99f &&
            fabs(hit.fraction-theta/3.14159265358979323846)<0.0003);
        HENKA_TEST_ASSERT(henka_physics_body_sweep_motion_against(w,body,field,(henka_vec3){0,10,0},
            rotation,true,&hit)==HENKA_SUCCESS && !hit.hit);
        HENKA_TEST_ASSERT(henka_physics_body_sweep_motion_against(w,body,field,zero,rotation,false,&hit)==HENKA_SUCCESS && !hit.hit);
        HENKA_TEST_ASSERT(henka_physics_body_set_angular_velocity(w,body,(henka_vec3){0,0,31.41592653589793f})==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_test_count_pair_events(w,HENKA_PHYSICS_EVENT_TRIGGER_ENTER,body,field)==1);
        HENKA_TEST_ASSERT(henka_physics_body_set_angular_velocity(w,body,zero)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_test_count_pair_events(w,HENKA_PHYSICS_EVENT_TRIGGER_EXIT,body,field)==1);
        henka_physics_world_destroy(w);
    }
}

static void henka_test_physics_angular_rollback(void)
{
    henka_physics_world* w=NULL;
    henka_scene* scene=NULL;
    henka_physics_body_id box,field;
    int32_t heights[]={0,0,0,0};
    HENKA_TEST_ASSERT(henka_scene_create(&scene)==HENKA_SUCCESS);
    const henka_entity entity=henka_scene_create_entity_named(scene,"Angular terrain boundary");
    HENKA_TEST_ASSERT(entity!=HENKA_INVALID_ENTITY);
    HENKA_TEST_ASSERT(henka_physics_world_create(&w)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_continuous_collision(w,true)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_angular_collision(w,true)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(w,(henka_vec3){0,0,0})==HENKA_SUCCESS);
    henka_physics_body_desc desc=henka_test_physics_body(HENKA_PHYSICS_BODY_STATIC,
        henka_physics_collider_heightfield(2,2,4,heights,(henka_vec3){-2,0,-2}),(henka_vec3){0,0,0});
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&field)==HENKA_SUCCESS);
    desc=henka_test_physics_body(HENKA_PHYSICS_BODY_DYNAMIC,
        henka_physics_collider_oriented_box((henka_vec3){1,0.5f,1}),(henka_vec3){0,0.5f,0});
    desc.linked_scene=scene;desc.linked_entity=entity;
    /* A tangent initial contact is still uncertified for blocking motion. */
    desc.angular_velocity.y=1;
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&box)==HENKA_SUCCESS);
    henka_physics_body_state before,after;
    henka_transform before_scene,after_scene;
    HENKA_TEST_ASSERT(henka_physics_body_get_state(w,box,&before)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_transform(scene,entity,&before_scene)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_ERROR_LIMIT);
    HENKA_TEST_ASSERT(henka_physics_body_get_state(w,box,&after)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_get_entity_transform(scene,entity,&after_scene)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(memcmp(&before,&after,sizeof(before))==0 && memcmp(&before_scene,&after_scene,sizeof(before_scene))==0);
    HENKA_TEST_ASSERT(henka_physics_body_destroy(w,field)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_step_fixed(w)==HENKA_SUCCESS);
    henka_physics_world_destroy(w);henka_scene_destroy(scene);
}

/* Exercise both former simultaneous-pair and global-group ceilings. */
static void henka_test_physics_large_impact_batch(void)
{
    enum { BODY_COUNT=513 };
    henka_physics_world* w=NULL;
    henka_physics_body_id floor,body;
    henka_physics_body_id ids[BODY_COUNT];
    henka_physics_body_state state;
    const size_t baseline=henka_memory_get_allocation_count();

    HENKA_TEST_ASSERT(henka_physics_world_create(&w)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_continuous_collision(w,true)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_gravity(w,(henka_vec3){0,0,0})==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_physics_world_set_fixed_timestep(w,0.125f)==HENKA_SUCCESS);

    henka_physics_body_desc desc=henka_test_physics_body(
        HENKA_PHYSICS_BODY_STATIC,
        henka_physics_collider_plane((henka_vec3){0,1,0},0),
        (henka_vec3){0,0,0});
    desc.material=(henka_physics_material){0,0,0,0,0};
    HENKA_TEST_ASSERT(henka_physics_body_create(w,&desc,&floor)==HENKA_SUCCESS);

    for (size_t i=0;i<BODY_COUNT;++i)
    {
        desc=henka_test_physics_body(
            HENKA_PHYSICS_BODY_DYNAMIC,
            henka_physics_collider_sphere(0.5f),
            (henka_vec3){(float)i*3.0f,1,0});
        desc.material=(henka_physics_material){0,0,0,0,0};
        desc.linear_velocity=(henka_vec3){0,-8,0};

        const henka_result created=henka_physics_body_create(w,&desc,&body);
        if (created!=HENKA_SUCCESS)
        {
            henka_physics_world_destroy(w);
            HENKA_TEST_ASSERT(created==HENKA_SUCCESS);
            return;
        }

        ids[i]=body;
    }

    const henka_result stepped=henka_physics_world_step_fixed(w);
    if (stepped!=HENKA_SUCCESS)
    {
        henka_physics_world_destroy(w);
        HENKA_TEST_ASSERT(stepped==HENKA_SUCCESS);
        return;
    }

    const henka_physics_contact_solver_stats stats=
        henka_physics_world_get_contact_solver_stats(w);

    HENKA_TEST_ASSERT(stats.impact_batches==1U);
    HENKA_TEST_ASSERT(stats.impact_pairs==BODY_COUNT);
    HENKA_TEST_ASSERT(stats.impact_rows==BODY_COUNT);

    for (size_t i=0;i<BODY_COUNT;++i)
    {
        HENKA_TEST_ASSERT(henka_physics_body_get_state(w,ids[i],&state)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(state.transform.position.y,0.5f,0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(state.linear_velocity.y,0,0.0001f);
        HENKA_TEST_ASSERT(henka_test_count_pair_events(
            w,HENKA_PHYSICS_EVENT_COLLISION_ENTER,floor,ids[i])==1U);
    }

    henka_physics_world_destroy(w);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count()==baseline);
}

void henka_test_physics(void)
{
    henka_test_physics_angular_sweep();
    henka_test_physics_orbital_rotation();
    henka_test_physics_orbit_near_jambs();
    henka_test_physics_angular_plane_invariant();
    henka_test_physics_angular_compound();
    henka_test_physics_angular_heightfield();
    henka_test_physics_angular_rollback();
    henka_test_physics_compound();
    henka_test_physics_compound_mixed();
    henka_test_physics_oriented_box();
    henka_test_physics_contact_patch();
    henka_test_physics_global_contact_convergence();
    henka_test_physics_contact_warm_start();
    henka_test_physics_global_contact_capacity();
    henka_test_physics_ccd_traversal_capacity();
    henka_test_physics_compound_support_patch();
    henka_test_physics_compound_normal_groups();
    henka_test_physics_mesh_face_groups();
    henka_test_physics_mesh_manifold_gap();
    henka_test_physics_mesh_sphere_seam();
    henka_test_physics_continuous_heightfield();
    henka_test_physics_runtime_joints();
    henka_test_physics_coupled_ground_joint();
    henka_test_physics_coupled_mid_tick_impact();
    henka_test_physics_simultaneous_impacts();
    henka_test_physics_large_impact_batch();
    henka_test_physics_ccd_warm_start();
    henka_test_physics_continuous_mesh_face_patch();
    henka_test_physics_joint_capacity();
    henka_test_physics_owned_geometry_failure();
    henka_test_physics_continuous_rollback();
    henka_test_physics_continuous_query_boundaries();
    henka_test_physics_continuous_mesh();
    henka_test_physics_continuous_primitives();
    henka_test_physics_continuous_relative_motion();
    henka_test_physics_stationary_axis_rejection();
    henka_test_physics_broadphase_order_and_motion();
    henka_test_physics_broadphase_allocation_fallback();
    henka_test_physics_traversal_snap_publishes_support_contact();
    henka_test_physics_traversal_support_does_not_rebound();
    henka_test_physics_non_traversal_contact_keeps_restitution();
    henka_test_physics_continuous_plane();
    HENKA_TEST_ASSERT(strcmp(henka_physics_body_type_get_label(HENKA_PHYSICS_BODY_DYNAMIC), "Dynamic") == 0);
    HENKA_TEST_ASSERT(strcmp(henka_physics_body_type_get_label(HENKA_PHYSICS_BODY_STATIC), "Static") == 0);
    HENKA_TEST_ASSERT(strcmp(henka_physics_body_type_get_label(HENKA_PHYSICS_BODY_KINEMATIC), "Kinematic") == 0);
    HENKA_TEST_ASSERT(strcmp(henka_physics_shape_type_get_label(HENKA_PHYSICS_SHAPE_BOX), "AABB") == 0);
    HENKA_TEST_ASSERT(strcmp(henka_physics_shape_type_get_label(HENKA_PHYSICS_SHAPE_SPHERE), "Sphere") == 0);
    HENKA_TEST_ASSERT(strcmp(henka_physics_shape_type_get_label(HENKA_PHYSICS_SHAPE_PLANE), "Plane") == 0);
    HENKA_TEST_ASSERT(strcmp(henka_physics_shape_type_get_label(HENKA_PHYSICS_SHAPE_HEIGHTFIELD), "Heightfield") == 0);
    HENKA_TEST_ASSERT(strcmp(henka_physics_shape_type_get_label(HENKA_PHYSICS_SHAPE_CAPSULE), "Capsule") == 0);
    HENKA_TEST_ASSERT(strcmp(henka_physics_event_type_get_label(HENKA_PHYSICS_EVENT_COLLISION_ENTER), "Collision Enter") == 0);
    HENKA_TEST_ASSERT(strcmp(henka_physics_event_type_get_label(HENKA_PHYSICS_EVENT_COLLISION_STAY), "Collision Stay") == 0);
    HENKA_TEST_ASSERT(strcmp(henka_physics_event_type_get_label(HENKA_PHYSICS_EVENT_COLLISION_EXIT), "Collision Exit") == 0);
    HENKA_TEST_ASSERT(strcmp(henka_physics_event_type_get_label(HENKA_PHYSICS_EVENT_TRIGGER_ENTER), "Trigger Enter") == 0);
    HENKA_TEST_ASSERT(strcmp(henka_physics_event_type_get_label(HENKA_PHYSICS_EVENT_TRIGGER_STAY), "Trigger Stay") == 0);
    HENKA_TEST_ASSERT(strcmp(henka_physics_event_type_get_label(HENKA_PHYSICS_EVENT_TRIGGER_EXIT), "Trigger Exit") == 0);
    HENKA_TEST_ASSERT(strcmp(henka_physics_event_type_get_label((henka_physics_event_type)-1), "Unknown") == 0);
    henka_test_physics_motion_and_materials();
    henka_test_physics_direct_state_setters();
    henka_test_physics_world_configuration();
    henka_test_physics_contacts_and_events();
    henka_test_physics_capsule_contacts_and_raycast();
    henka_test_physics_capsule_box_separation();
    henka_test_physics_axis_aligned_box_rotation_boundary();
    henka_test_physics_shape_pairs_and_raycast();
    henka_test_physics_kinematic_static_surface_shape_pairs();
    henka_test_physics_static_only_shape_boundaries();
    henka_test_physics_triangle_mesh_contract();
    henka_test_physics_triangle_mesh_shape_pairs();
    henka_test_physics_triangle_mesh_kinematic_shape_pair(
        henka_physics_collider_sphere(0.5f));
    henka_test_physics_triangle_mesh_kinematic_shape_pair(
        henka_physics_collider_capsule(0.5f, 0.5f));
    henka_test_physics_triangle_mesh_kinematic_shape_pair(
        henka_physics_collider_box((henka_vec3){0.5f, 0.5f, 0.5f}));
    henka_test_physics_pair_filters_and_response();
    henka_test_physics_scene_link();
    henka_test_physics_scene_link_hierarchy();
    henka_test_physics_scene_link_transaction();
    henka_test_physics_editor_box_checkpoint_transaction();
    henka_test_physics_scene_link_survives_scene_destroy();
    henka_test_physics_validation_and_tracking();
    henka_test_physics_destroy_preserves_contact_continuity();
    henka_test_physics_transactional_allocation_failure();
    henka_test_physics_numeric_failures();
    henka_test_physics_query_and_accumulator_hardening();
    henka_test_physics_capacity_growth();
}
