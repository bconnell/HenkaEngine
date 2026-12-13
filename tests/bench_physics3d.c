#include <henka/core.h>
#include <henka/memory.h>
#include <henka/physics.h>
#include <henka/time.h>

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct benchmark_measurement
{
    double total_seconds;
    double maximum_seconds;
    size_t samples;
} benchmark_measurement;

#define REQUIRE(condition)                                      \
    do                                                          \
    {                                                           \
        if (!(condition))                                       \
        {                                                       \
            fprintf(stderr,                                     \
                "Benchmark assertion failed at %s:%d: %s\n",    \
                __FILE__, __LINE__, #condition);                 \
            goto cleanup;                                       \
        }                                                       \
    } while (0)

static henka_physics_body_desc benchmark_body(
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

static bool benchmark_step(
    henka_physics_world* world,
    benchmark_measurement* measurement)
{
    henka_time_state timer = {0};
    henka_result result;
    double seconds;

    henka_time_reset(&timer);

    result = henka_physics_world_step_fixed(world);

    henka_time_tick(&timer);

    if (result != HENKA_SUCCESS)
    {
        fprintf(stderr, "Fixed step failed: %d\n", (int)result);
        return false;
    }

    seconds = timer.delta_seconds;

    if (!isfinite(seconds) || seconds < 0.0)
    {
        return false;
    }

    measurement->total_seconds += seconds;

    if (seconds > measurement->maximum_seconds)
    {
        measurement->maximum_seconds = seconds;
    }

    ++measurement->samples;

    return true;
}

static bool benchmark_report(
    const char* name,
    size_t body_count,
    const benchmark_measurement* measurement,
    size_t contact_count)
{
    double mean_ms;
    double maximum_ms;

    if (measurement->samples == 0U ||
        !isfinite(measurement->total_seconds) ||
        measurement->total_seconds <= 0.0)
    {
        fprintf(stderr, "Insufficient timing evidence: %s\n", name);
        return false;
    }

    mean_ms = measurement->total_seconds * 1000.0 /
        (double)measurement->samples;

    maximum_ms = measurement->maximum_seconds * 1000.0;

    printf(
        "PHYSICS3D_BENCHMARK workload=%s bodies=%zu "
        "ticks=%zu contacts=%zu mean_ms=%.6f max_ms=%.6f "
        "budget_60hz_percent=%.3f\n",
        name,
        body_count,
        measurement->samples,
        contact_count,
        mean_ms,
        maximum_ms,
        mean_ms * 6.0);

    return true;
}

static bool benchmark_sparse(
    size_t body_count,
    bool continuous)
{
    const size_t allocations_before =
        henka_memory_get_allocation_count();

    henka_physics_world* world = NULL;
    benchmark_measurement measurement = {0};
    size_t contact_count = 0U;
    bool passed = false;

    REQUIRE(henka_physics_world_create(&world) == HENKA_SUCCESS);

    REQUIRE(henka_physics_world_set_gravity(
        world, (henka_vec3){0.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);

    REQUIRE(henka_physics_world_set_fixed_timestep(
        world, 1.0f / 60.0f) == HENKA_SUCCESS);

    REQUIRE(henka_physics_world_set_continuous_collision(
        world, continuous) == HENKA_SUCCESS);

    for (size_t index = 0U; index < body_count; ++index)
    {
        henka_physics_body_id id = HENKA_INVALID_PHYSICS_BODY_ID;

        henka_physics_body_desc desc = benchmark_body(
            HENKA_PHYSICS_BODY_DYNAMIC,
            henka_physics_collider_sphere(0.25f),
            (henka_vec3){
                (float)(index % 32U) * 4.0f,
                0.0f,
                (float)(index / 32U) * 4.0f
            });

        desc.linear_velocity = (henka_vec3){0.1f, 0.0f, 0.0f};

        REQUIRE(henka_physics_body_create(
            world, &desc, &id) == HENKA_SUCCESS);

        REQUIRE(id != HENKA_INVALID_PHYSICS_BODY_ID);
    }

    REQUIRE(henka_physics_world_get_body_count(world) == body_count);

    /* Warm reusable runtime storage before measuring. */
    for (unsigned int tick = 0U; tick < 5U; ++tick)
    {
        REQUIRE(henka_physics_world_step_fixed(world) == HENKA_SUCCESS);
    }

    /* These are repeatable fixture samples, not product limits. */
    for (unsigned int tick = 0U; tick < 60U; ++tick)
    {
        REQUIRE(benchmark_step(world, &measurement));

        (void)henka_physics_world_get_contacts(
            world, &contact_count);

        REQUIRE(contact_count == 0U);
        REQUIRE(henka_physics_world_get_body_count(world) == body_count);
    }

    REQUIRE(benchmark_report(
        continuous ? "sparse-ccd" : "sparse-discrete",
        body_count,
        &measurement,
        contact_count));

    passed = true;

cleanup:
    henka_physics_world_destroy(world);

    if (henka_memory_get_allocation_count() != allocations_before)
    {
        fprintf(stderr, "Sparse workload allocation imbalance.\n");
        passed = false;
    }

    return passed;
}

static size_t benchmark_pair_events(
    const henka_physics_world* world,
    henka_physics_event_type type,
    henka_physics_body_id first,
    henka_physics_body_id second)
{
    size_t event_count = 0U;
    size_t matches = 0U;

    const henka_physics_event* events =
        henka_physics_world_get_events(world, &event_count);

    for (size_t index = 0U; index < event_count; ++index)
    {
        const henka_physics_event* event = &events[index];

        if (event->type == type &&
            ((event->contact.body_a == first &&
              event->contact.body_b == second) ||
             (event->contact.body_a == second &&
              event->contact.body_b == first)))
        {
            ++matches;
        }
    }

    return matches;
}

static bool benchmark_high_speed(
    const char* name,
    henka_physics_collider_desc moving_shape)
{
    const size_t allocations_before =
        henka_memory_get_allocation_count();

    henka_physics_world* world = NULL;
    benchmark_measurement measurement = {0};

    henka_physics_body_id moving = HENKA_INVALID_PHYSICS_BODY_ID;
    henka_physics_body_id wall = HENKA_INVALID_PHYSICS_BODY_ID;
    henka_physics_body_id trigger = HENKA_INVALID_PHYSICS_BODY_ID;
    henka_physics_body_id hidden = HENKA_INVALID_PHYSICS_BODY_ID;

    henka_physics_body_desc desc;
    henka_physics_body_state state = {0};

    size_t contact_count = 0U;
    bool passed = false;

    REQUIRE(henka_physics_world_create(&world) == HENKA_SUCCESS);

    REQUIRE(henka_physics_world_set_gravity(
        world, (henka_vec3){0.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);

    REQUIRE(henka_physics_world_set_fixed_timestep(
        world, 0.1f) == HENKA_SUCCESS);

    REQUIRE(henka_physics_world_set_continuous_collision(
        world, true) == HENKA_SUCCESS);

    desc = benchmark_body(
        HENKA_PHYSICS_BODY_DYNAMIC,
        moving_shape,
        (henka_vec3){-5.0f, 0.0f, 0.0f});

    desc.material = (henka_physics_material){0};

    REQUIRE(henka_physics_body_create(
        world, &desc, &moving) == HENKA_SUCCESS);

    desc = benchmark_body(
        HENKA_PHYSICS_BODY_STATIC,
        henka_physics_collider_box(
            (henka_vec3){0.01f, 3.0f, 3.0f}),
        (henka_vec3){0.0f, 0.0f, 0.0f});

    desc.material = (henka_physics_material){0};

    REQUIRE(henka_physics_body_create(
        world, &desc, &wall) == HENKA_SUCCESS);

    desc.collider.is_trigger = true;
    desc.transform.position.x = -2.0f;

    REQUIRE(henka_physics_body_create(
        world, &desc, &trigger) == HENKA_SUCCESS);

    desc.transform.position.x = 2.0f;

    REQUIRE(henka_physics_body_create(
        world, &desc, &hidden) == HENKA_SUCCESS);

    REQUIRE(henka_physics_world_get_body_count(world) == 4U);

    for (unsigned int trial = 0U; trial < 105U; ++trial)
    {
        benchmark_measurement warmup = {0};

        REQUIRE(henka_physics_world_reset(world) == HENKA_SUCCESS);

        REQUIRE(henka_physics_body_set_linear_velocity(
            world,
            moving,
            (henka_vec3){100.0f, 0.0f, 0.0f}) == HENKA_SUCCESS);

        /* Reset and velocity assignment are outside the timed region. */
        REQUIRE(benchmark_step(
            world, trial < 5U ? &warmup : &measurement));

        REQUIRE(henka_physics_body_get_state(
            world, moving, &state) == HENKA_SUCCESS);

        REQUIRE(fabsf(state.transform.position.x + 0.26f) <= 0.00002f);
        REQUIRE(fabsf(state.linear_velocity.x) <= 0.00001f);

        REQUIRE(benchmark_pair_events(
            world,
            HENKA_PHYSICS_EVENT_COLLISION_ENTER,
            moving,
            wall) == 1U);

        REQUIRE(benchmark_pair_events(
            world,
            HENKA_PHYSICS_EVENT_TRIGGER_ENTER,
            moving,
            trigger) == 1U);

        REQUIRE(benchmark_pair_events(
            world,
            HENKA_PHYSICS_EVENT_TRIGGER_ENTER,
            moving,
            hidden) == 0U);

        (void)henka_physics_world_get_contacts(
            world, &contact_count);
    }

    REQUIRE(benchmark_report(
        name, 4U, &measurement, contact_count));

    passed = true;

cleanup:
    henka_physics_world_destroy(world);

    if (henka_memory_get_allocation_count() != allocations_before)
    {
        fprintf(stderr, "High-speed workload allocation imbalance.\n");
        passed = false;
    }

    return passed;
}

int main(void)
{
    const size_t allocations_before =
        henka_memory_get_allocation_count();

    const size_t body_counts[] = {64U, 256U, 512U};

    for (size_t mode = 0U; mode < 2U; ++mode)
    {
        for (size_t index = 0U;
             index < sizeof(body_counts) / sizeof(body_counts[0]);
             ++index)
        {
            if (!benchmark_sparse(body_counts[index], mode != 0U))
            {
                return EXIT_FAILURE;
            }
        }
    }

    if (!benchmark_high_speed(
            "sphere-thin-wall",
            henka_physics_collider_sphere(0.25f)) ||
        !benchmark_high_speed(
            "capsule-thin-wall",
            henka_physics_collider_capsule(0.25f, 0.5f)) ||
        !benchmark_high_speed(
            "box-thin-wall",
            henka_physics_collider_box(
                (henka_vec3){0.25f, 0.5f, 0.25f})))
    {
        return EXIT_FAILURE;
    }

    if (henka_memory_get_allocation_count() != allocations_before)
    {
        fprintf(stderr, "Overall benchmark allocation imbalance.\n");
        return EXIT_FAILURE;
    }

    puts("PHYSICS3D_BENCHMARK_PASS workloads=9 allocation_balance=clean");

    return EXIT_SUCCESS;
}
