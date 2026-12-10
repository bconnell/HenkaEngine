#include <henka/controller2d_scene.h>
#include <henka/scene2d.h>

#include "scene_internal.h"

henka_result henka_controller2d_step_scene(henka_scene* scene, henka_entity entity,
    const henka_controller2d_config* config, const henka_physics2d_box* boxes, size_t count,
    henka_controller2d_input input, float dt, henka_controller2d_state* state,
    henka_physics2d_motion* out_motion)
{
    henka_transform transform;
    henka_scene2d_transform planar;
    henka_entity parent;
    henka_controller2d_state next;
    henka_physics2d_motion motion;
    henka_result result;
    if (scene == NULL || state == NULL || out_motion == NULL ||
        !henka_scene_is_entity_valid(scene, entity))
        return HENKA_ERROR_INVALID_ARGUMENT;
    if ((scene->linked_physics_ref_count != 0U || scene->linked_physics2d_owner != NULL) || henka_scene_is_entity_transform_locked(scene, entity))
        return HENKA_ERROR_INVALID_STATE;
    result = henka_scene_get_entity_parent(scene, entity, &parent);
    if (result != HENKA_SUCCESS) return result;
    if (parent != HENKA_INVALID_ENTITY) return HENKA_ERROR_INVALID_STATE;
    result = henka_scene_get_entity_local_transform(scene, entity, &transform);
    if (result != HENKA_SUCCESS) return result;
    result = henka_scene2d_transform_decode(&transform, &planar);
    if (result != HENKA_SUCCESS) return result;
    next = *state;
    result = henka_controller2d_step(config, boxes, count, input, dt, &planar.position, &next, &motion);
    if (result != HENKA_SUCCESS) return result;
    /* Preserve the exact existing rotation, scale and layer depth. */
    transform.position.x = planar.position.x;
    transform.position.y = planar.position.y;
    result = henka_scene_set_entity_local_transform(scene, entity, transform);
    if (result != HENKA_SUCCESS) return result;
    *state = next;
    *out_motion = motion;
    return HENKA_SUCCESS;
}
