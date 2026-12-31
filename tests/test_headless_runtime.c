#include <stdio.h>
#include <float.h>
#include <math.h>

#include <henka/camera.h>
#include <henka/math.h>
#include <henka/physics.h>
#include <henka/scene.h>
#include <henka/time.h>

int main(void)
{
    henka_camera camera;
    henka_scene* scene = NULL;
    henka_physics_world* physics = NULL;
    henka_entity entity;
    henka_time_state time_state;

    camera = henka_camera_create_perspective(1.0f, 1.0f, 0.1f, 100.0f);
    if (!henka_camera_is_valid(&camera))
    {
        return 1;
    }
    if (henka_scene_create(&scene) != HENKA_SUCCESS || scene == NULL)
    {
        return 2;
    }
    if (henka_scene_set_camera(scene, &camera) != HENKA_SUCCESS)
    {
        henka_scene_destroy(scene);
        return 3;
    }
    entity = henka_scene_create_entity_named(scene, "headless");
    if (entity == HENKA_INVALID_ENTITY || !henka_scene_is_entity_valid(scene, entity))
    {
        henka_scene_destroy(scene);
        return 4;
    }
    if (henka_physics_world_create(&physics) != HENKA_SUCCESS || physics == NULL)
    {
        henka_scene_destroy(scene);
        return 5;
    }
    {
        const henka_ray ray = {{0.0f, 0.0f, 3.0f}, {0.0f, 0.0f, -FLT_MIN}};
        const henka_bounds bounds = {{0.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f}};
        const henka_interaction_desc action = {true, 4.0f, "Inspect"};
        henka_entity hit = HENKA_INVALID_ENTITY;
        float distance = 0.0f;
        const uint64_t revision = henka_scene_get_render_revision(scene);
        /* Rendering settings have an explicit minimum input magnitude. */
        henka_scene_set_light_direction(scene, (henka_vec3){0.0f, -5.0e-7f, 0.0f});
        if (henka_scene_get_render_revision(scene) != revision ||
            henka_scene_set_entity_local_bounds(scene, entity, bounds) != HENKA_SUCCESS ||
            henka_scene_set_entity_interaction(scene, entity, &action) != HENKA_SUCCESS ||
            henka_scene_pick_entity(scene, ray, &hit, &distance) != HENKA_SUCCESS ||
            hit != entity || fabsf(distance - 2.0f) > 0.0001f ||
            !henka_scene_find_available_interaction(scene, ray, HENKA_INVALID_ENTITY,
                ray.origin, &hit) || hit != entity)
        {
            fputs("headless direction/interaction contract failed\n", stderr);
            henka_physics_world_destroy(physics);
            henka_scene_destroy(scene);
            return 7;
        }
    }
    henka_time_reset(&time_state);
    henka_time_tick(&time_state);
    if (!time_state.initialized)
    {
        henka_physics_world_destroy(physics);
        henka_scene_destroy(scene);
        return 6;
    }

    henka_physics_world_destroy(physics);
    henka_scene_destroy(scene);
    puts("headless runtime smoke passed");
    return 0;
}
