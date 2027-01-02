/* Material history borrows immutable manager textures. The recipe travels
 * with the texture, independent of later edits to the working layers. */

#include "native_paint_texture.h"


static henka_result sandbox3d_apply_paint_material(sandbox3d_state* state)
{
    if (!sandbox3d_authoring_paint_uses_default_uv0(state->authoring_object))
        return HENKA_ERROR_INVALID_STATE;
    const henka_entity entity = sandbox3d_authoring_object_get_entity(state->authoring_object);
    sandbox3d_material_editor_binding* binding = sandbox3d_find_material_binding(state,entity);
    if (!binding || !binding->instance || !binding->asset || binding->instance->definition != binding->asset ||
        entity != state->native_authoring_material_entity || !state->native_authoring_material_asset ||
        sandbox3d_authoring_object_has_preview(state->authoring_object))
        return HENKA_ERROR_INVALID_STATE;
    henka_material effective;
    if (henka_assets_get_material_instance_material(binding->instance,&effective) != HENKA_SUCCESS ||
        effective.base_color_uv_set != 0) return HENKA_ERROR_INVALID_STATE;
    sandbox3d_tile image;
    sandbox3d_paint_composite(sandbox3d_authoring_paint(state->authoring_object),NULL,&image);
    henka_texture* texture = NULL;
    henka_result result = sandbox3d_paint_texture(state->engine,&image,NULL,&texture);
    if (result != HENKA_SUCCESS) return result;
    const henka_material_instance previous = *binding->instance;
    henka_material_instance candidate = previous;
    result = henka_assets_material_instance_set_texture(
        &candidate,HENKA_MATERIAL_TEXTURE_SLOT_BASE_COLOR,texture);
    if (result == HENKA_SUCCESS)
        result = henka_assets_apply_material_instance_to_entity(&candidate,state->scene,entity);
    if (result == HENKA_SUCCESS)
    {
        *binding->instance = candidate;
        sandbox3d_material_history_push_undo(binding,&previous);
    }
    return result;
}
