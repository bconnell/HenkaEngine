#include <math.h>
#include <stdio.h>

#include <henka/engine.h>
#include <henka/scene.h>
#include <henka/sprite2d.h>

#include "../engine/src/henka_internal.h"

int main(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_scene* clone = NULL;
    henka_mesh* mesh = NULL;
    henka_mesh* occupied = NULL;
    henka_entity entity;
    henka_sprite2d_region region = {64U, 32U, 16U, 8U, 16U, 16U, 16.0f,
        {0.5f, 0.5f}, false, false, false};
    henka_scene2d_transform planar = {{3.0f, -2.0f}, 0.7f, {2.0f, 1.0f}, 4.0f};
    henka_scene2d_transform decoded;
    henka_transform transform;
    int exit_code = 1;
    const char* failure = "engine creation";

    config.application_name = "Henka 2D Sprite Mesh Test";
    config.window_width = 128;
    config.window_height = 128;
    config.enable_vsync = false;
    if (henka_engine_create(&config, &engine) != HENKA_SUCCESS)
        goto cleanup;
    failure = "sprite mesh upload";
    if (henka_sprite2d_create_mesh(engine, &region, &mesh) != HENKA_SUCCESS ||
        mesh == NULL || mesh->primitive != HENKA_MESH_PRIMITIVE_TRIANGLES ||
        mesh->vertex_count != 4 || mesh->index_count != 6)
        goto cleanup;
    failure = "occupied output preservation";
    occupied = mesh;
    if (henka_sprite2d_create_mesh(engine, &region, &occupied) != HENKA_ERROR_INVALID_ARGUMENT ||
        occupied != mesh)
        goto cleanup;
    occupied = NULL;
    failure = "invalid region rejection";
    region.width = 65U;
    if (henka_sprite2d_create_mesh(engine, &region, &occupied) != HENKA_ERROR_INVALID_ARGUMENT ||
        occupied != NULL)
        goto cleanup;
    failure = "canonical scene entity";
    if (henka_scene_create(&scene) != HENKA_SUCCESS)
        goto cleanup;
    entity = henka_scene_create_entity_named(scene, "Atlas sprite");
    if (entity == HENKA_INVALID_ENTITY ||
        henka_scene2d_transform_encode(&planar, &transform) != HENKA_SUCCESS ||
        henka_scene_set_entity_local_transform(scene, entity, transform) != HENKA_SUCCESS ||
        henka_scene_set_entity_mesh(scene, entity, mesh) != HENKA_SUCCESS ||
        henka_scene_clone(scene, &clone) != HENKA_SUCCESS ||
        !henka_scene_is_entity_valid(clone, entity) ||
        henka_scene_get_entity_local_transform(clone, entity, &transform) != HENKA_SUCCESS ||
        henka_scene2d_transform_decode(&transform, &decoded) != HENKA_SUCCESS ||
        decoded.position.x != planar.position.x || decoded.position.y != planar.position.y ||
        decoded.scale.x != planar.scale.x || decoded.scale.y != planar.scale.y ||
        decoded.depth != planar.depth || fabsf(decoded.rotation_radians - planar.rotation_radians) > 0.00001f)
        goto cleanup;
    exit_code = 0;

cleanup:
    if (clone != NULL) henka_scene_destroy(clone);
    if (scene != NULL) henka_scene_destroy(scene);
    if (occupied != NULL && occupied != mesh) henka_mesh_destroy(occupied);
    if (mesh != NULL) henka_mesh_destroy(mesh);
    if (engine != NULL) henka_engine_destroy(engine);
    if (exit_code != 0)
        fprintf(stderr, "2D sprite mesh integration failed: %s\n", failure);
    return exit_code;
}
