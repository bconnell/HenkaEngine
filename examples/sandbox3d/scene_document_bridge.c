#include "scene_document_bridge.h"
#include "native_scene_metadata.h"

#include <stdio.h>
#include <string.h>

#include <henka/memory.h>
#include <henka/persistence.h>
#include <henka/authoring_mesh.h>
#include <henka/scene.h>

#include "../../engine/src/core/checked.h"

typedef struct sandbox3d_scene_document_binding
{
    henka_scene_document_id document_id;
    henka_entity entity;
} sandbox3d_scene_document_binding;

struct sandbox3d_scene_document_bridge
{
    henka_scene_document* document;
    henka_scene* scene;
    henka_asset_manager* assets;
    char project_root[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    bool play_locked;
    size_t binding_count,binding_capacity;
    sandbox3d_scene_document_binding* bindings;
};

static size_t sandbox3d_scene_document_bridge_find_document_index(
    const sandbox3d_scene_document_bridge* bridge,
    henka_scene_document_id document_id)
{
    size_t index;
    if (bridge == NULL || document_id == HENKA_INVALID_SCENE_DOCUMENT_ID)
    {
        return SIZE_MAX;
    }
    for (index = 0U; index < bridge->binding_count; ++index)
    {
        if (bridge->bindings[index].document_id == document_id)
        {
            return index;
        }
    }
    return SIZE_MAX;
}

static henka_result sandbox3d_scene_document_bridge_apply_hierarchy_links(
    const sandbox3d_scene_document_bridge* bridge,
    henka_scene* scene,
    const henka_scene_document_id* parent_ids,
    const henka_entity* entities,
    const henka_entity* parent_entities,
    const henka_entity* proxy_entities,
    size_t binding_count,
    bool* applied,
    size_t* applied_order,
    size_t* out_applied_count)
{
    size_t applied_count = 0U;

    if (bridge == NULL || scene == NULL || parent_ids == NULL ||
        entities == NULL || parent_entities == NULL || proxy_entities == NULL || applied == NULL ||
        applied_order == NULL || out_applied_count == NULL ||
        binding_count != bridge->binding_count)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    while (applied_count < binding_count)
    {
        bool made_progress = false;
        size_t index;

        for (index = 0U; index < binding_count; ++index)
        {
            size_t parent_index;
            henka_result result;

            if (applied[index])
            {
                continue;
            }
            parent_index = parent_ids[index] == HENKA_INVALID_SCENE_DOCUMENT_ID
                ? SIZE_MAX
                : sandbox3d_scene_document_bridge_find_document_index(
                    bridge, parent_ids[index]);
            if (parent_index != SIZE_MAX && !applied[parent_index])
            {
                continue;
            }
            /* Record this item before any mutation so an unexpected live
             * failure can restore both the hierarchy and prior pinned proxy. */
            applied_order[applied_count++] = index;
            henka_entity previous_proxy=HENKA_INVALID_ENTITY;
            result=henka_scene_get_entity_interaction_proxy_parent(scene,entities[index],&previous_proxy);
            if(result==HENKA_SUCCESS && previous_proxy!=HENKA_INVALID_ENTITY && previous_proxy!=proxy_entities[index])
                result=henka_scene_set_entity_interaction_proxy_parent(scene,entities[index],HENKA_INVALID_ENTITY);
            if(result==HENKA_SUCCESS)
                result=henka_scene_set_entity_parent(scene,entities[index],parent_entities[index],HENKA_SCENE_PARENT_KEEP_WORLD);
            if(result==HENKA_SUCCESS)
                result=henka_scene_set_entity_interaction_proxy_parent(scene,entities[index],proxy_entities[index]);
            if (result != HENKA_SUCCESS)
            {
                *out_applied_count = applied_count;
                return result;
            }
            applied[index] = true;
            made_progress = true;
        }
        if (!made_progress)
        {
            *out_applied_count = applied_count;
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    *out_applied_count = applied_count;
    return HENKA_SUCCESS;
}

static size_t sandbox3d_scene_document_bridge_find_entity_index(
    const sandbox3d_scene_document_bridge* bridge,
    henka_entity entity)
{
    size_t index;
    if (bridge == NULL || entity == HENKA_INVALID_ENTITY)
    {
        return SIZE_MAX;
    }
    for (index = 0U; index < bridge->binding_count; ++index)
    {
        if (bridge->bindings[index].entity == entity)
        {
            return index;
        }
    }
    return SIZE_MAX;
}

static henka_result sandbox3d_scene_document_bridge_get_bound_object(
    const sandbox3d_scene_document_bridge* bridge,
    henka_scene_document_id document_id,
    henka_scene_document_object* out_object,
    henka_entity* out_entity)
{
    const size_t binding_index =
        sandbox3d_scene_document_bridge_find_document_index(bridge, document_id);
    if (bridge == NULL || out_object == NULL || out_entity == NULL ||
        binding_index == SIZE_MAX ||
        !henka_scene_is_entity_valid(
            bridge->scene, bridge->bindings[binding_index].entity))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (henka_scene_document_get_object(
            bridge->document, document_id, out_object) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_entity = bridge->bindings[binding_index].entity;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_scene_document_bridge_create(
    henka_scene_document* document,
    henka_scene* scene,
    sandbox3d_scene_document_bridge** out_bridge)
{
    sandbox3d_scene_document_bridge* bridge;
    if (out_bridge == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_bridge = NULL;
    if (document == NULL || scene == NULL ||
        henka_scene_document_validate(document) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    bridge = (sandbox3d_scene_document_bridge*)henka_calloc(1U, sizeof(*bridge));
    if (bridge == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    bridge->document = document;
    bridge->scene = scene;
    *out_bridge = bridge;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_scene_document_bridge_set_asset_manager(
    sandbox3d_scene_document_bridge* bridge,
    henka_asset_manager* assets)
{
    if (bridge == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    bridge->assets = assets;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_scene_document_bridge_set_project_assets(
    sandbox3d_scene_document_bridge* bridge, henka_asset_manager* assets,
    const char* project_root)
{
    if (!bridge || !project_root || !project_root[0])
        return HENKA_ERROR_INVALID_ARGUMENT;
    const size_t length = strlen(project_root);
    if (length >= sizeof(bridge->project_root)) return HENKA_ERROR_LIMIT;
    memcpy(bridge->project_root, project_root, length + 1U);
    bridge->assets = assets;
    return HENKA_SUCCESS;
}

void sandbox3d_scene_document_bridge_destroy(
    sandbox3d_scene_document_bridge* bridge)
{
    if(bridge)henka_free(bridge->bindings);
    henka_free(bridge);
}

size_t sandbox3d_scene_document_bridge_get_binding_count(
    const sandbox3d_scene_document_bridge* bridge)
{
    return bridge == NULL ? 0U : bridge->binding_count;
}

henka_result sandbox3d_scene_document_bridge_get_binding_at(
    const sandbox3d_scene_document_bridge* bridge,
    size_t index,
    henka_scene_document_id* out_document_id,
    henka_entity* out_entity)
{
    if (out_document_id != NULL)
    {
        *out_document_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    }
    if (out_entity != NULL)
    {
        *out_entity = HENKA_INVALID_ENTITY;
    }
    if (bridge == NULL || out_document_id == NULL || out_entity == NULL ||
        index >= bridge->binding_count ||
        !henka_scene_is_entity_valid(bridge->scene, bridge->bindings[index].entity))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_document_id = bridge->bindings[index].document_id;
    *out_entity = bridge->bindings[index].entity;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_scene_document_bridge_validate(
    const sandbox3d_scene_document_bridge* bridge)
{
    size_t document_count;
    size_t index;
    if (bridge == NULL || bridge->document == NULL || bridge->scene == NULL ||
        henka_scene_document_validate(bridge->document) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    document_count = henka_scene_document_get_object_count(bridge->document);
    if (document_count != bridge->binding_count)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (index = 0U; index < bridge->binding_count; ++index)
    {
        henka_scene_document_link_info info;
        if (henka_scene_document_get_link_info(
                bridge->document,
                bridge->bindings[index].document_id,
                &info) != HENKA_SUCCESS ||
            !henka_scene_is_entity_valid(bridge->scene, bridge->bindings[index].entity))
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    for (index = 0U; index < document_count; ++index)
    {
        henka_scene_document_link_info info;
        if (henka_scene_document_get_link_info_at(
                bridge->document,
                index,
                &info) != HENKA_SUCCESS ||
            sandbox3d_scene_document_bridge_find_document_index(
                bridge,
                info.id) == SIZE_MAX || info.has_2d_presentation)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    return HENKA_SUCCESS;
}

henka_result sandbox3d_scene_document_bridge_begin_play(
    sandbox3d_scene_document_bridge* bridge)
{
    if (bridge == NULL || bridge->play_locked ||
        sandbox3d_scene_document_bridge_validate(bridge) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (henka_world2d_scene_is_linked(bridge->scene))
    {
        return HENKA_ERROR_INVALID_STATE;
    }
    bridge->play_locked = true;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_scene_document_bridge_end_play(
    sandbox3d_scene_document_bridge* bridge)
{
    if (bridge == NULL || !bridge->play_locked)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    bridge->play_locked = false;
    return HENKA_SUCCESS;
}

bool sandbox3d_scene_document_bridge_is_play_locked(
    const sandbox3d_scene_document_bridge* bridge)
{
    return bridge != NULL && bridge->play_locked;
}

henka_scene* sandbox3d_scene_document_bridge_get_scene(
    const sandbox3d_scene_document_bridge* bridge)
{
    return bridge == NULL ? NULL : bridge->scene;
}

const henka_scene_document* sandbox3d_scene_document_bridge_get_document(
    const sandbox3d_scene_document_bridge* bridge)
{
    return bridge == NULL ? NULL : bridge->document;
}

henka_result sandbox3d_scene_document_bridge_apply_camera(
    const sandbox3d_scene_document_bridge* bridge)
{
    henka_camera camera;
    if (bridge == NULL || bridge->play_locked ||
        sandbox3d_scene_document_bridge_validate(bridge) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!henka_scene_document_has_camera(bridge->document))
    {
        return HENKA_SUCCESS;
    }
    if (henka_scene_document_get_camera(bridge->document, &camera) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return henka_scene_set_camera(bridge->scene, &camera);
}

henka_result sandbox3d_scene_document_bridge_sync_camera(
    sandbox3d_scene_document_bridge* bridge)
{
    henka_camera camera;
    if (bridge == NULL || bridge->play_locked ||
        sandbox3d_scene_document_bridge_validate(bridge) != HENKA_SUCCESS ||
        henka_scene_get_camera(bridge->scene, &camera) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return henka_scene_document_set_camera(bridge->document, &camera);
}

henka_result sandbox3d_scene_document_bridge_get_object(
    const sandbox3d_scene_document_bridge* bridge,
    henka_scene_document_id document_id,
    henka_scene_document_object* out_object)
{
    if (bridge == NULL || out_object == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return henka_scene_document_get_object(
        bridge->document, document_id, out_object);
}

henka_result sandbox3d_scene_document_bridge_reserve_bindings(
    sandbox3d_scene_document_bridge* bridge,size_t required)
{
    if(!bridge||bridge->play_locked)return HENKA_ERROR_INVALID_ARGUMENT;
    if(required<=bridge->binding_capacity)return HENKA_SUCCESS;
    size_t capacity,bytes;
    if(!henka_checked_array_capacity(bridge->binding_capacity,required,8U,sizeof(*bridge->bindings),
            HENKA_SCENE_ENTITY_SLOT_CAPACITY,&capacity)||
        !henka_checked_size_multiply(capacity,sizeof(*bridge->bindings),&bytes))
        return HENKA_ERROR_LIMIT;
    sandbox3d_scene_document_binding* bindings=henka_realloc(bridge->bindings,bytes);
    if(!bindings)return HENKA_ERROR_OUT_OF_MEMORY;
    bridge->bindings=bindings;bridge->binding_capacity=capacity;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_scene_document_bridge_bind(
    sandbox3d_scene_document_bridge* bridge,
    henka_scene_document_id document_id,
    henka_entity entity)
{
    henka_scene_document_object object;
    if (bridge == NULL || bridge->play_locked ||
        document_id == HENKA_INVALID_SCENE_DOCUMENT_ID ||
        entity == HENKA_INVALID_ENTITY ||
        sandbox3d_scene_document_bridge_find_document_index(bridge, document_id) != SIZE_MAX ||
        sandbox3d_scene_document_bridge_find_entity_index(bridge, entity) != SIZE_MAX ||
        !henka_scene_is_entity_valid(bridge->scene, entity) ||
        henka_scene_is_entity_helper(bridge->scene, entity) ||
        henka_scene_document_get_object(bridge->document, document_id, &object) != HENKA_SUCCESS ||
        (object.sprite2d.enabled || object.tilemap2d.enabled || object.light2d.kind!=HENKA_DOCUMENT_LIGHT2D_NONE))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (henka_world2d_scene_is_linked(bridge->scene))
    {
        return HENKA_ERROR_INVALID_STATE;
    }
    size_t required;
    if(!henka_checked_size_add(bridge->binding_count,1U,&required))return HENKA_ERROR_LIMIT;
    const henka_result reserved=sandbox3d_scene_document_bridge_reserve_bindings(bridge,required);
    if(reserved!=HENKA_SUCCESS)return reserved;
    bridge->bindings[bridge->binding_count++] =
        (sandbox3d_scene_document_binding){document_id, entity};
    return HENKA_SUCCESS;
}

henka_result sandbox3d_scene_document_bridge_unbind(
    sandbox3d_scene_document_bridge* bridge,
    henka_scene_document_id document_id)
{
    const size_t index =
        sandbox3d_scene_document_bridge_find_document_index(bridge, document_id);
    if (index == SIZE_MAX || bridge->play_locked)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (henka_world2d_scene_is_linked(bridge->scene))
    {
        return HENKA_ERROR_INVALID_STATE;
    }
    if (index + 1U < bridge->binding_count)
    {
        memmove(
            &bridge->bindings[index],
            &bridge->bindings[index + 1U],
            (bridge->binding_count - index - 1U) * sizeof(bridge->bindings[0]));
    }
    --bridge->binding_count;
    bridge->bindings[bridge->binding_count] =
        (sandbox3d_scene_document_binding){HENKA_INVALID_SCENE_DOCUMENT_ID, HENKA_INVALID_ENTITY};
    return HENKA_SUCCESS;
}

henka_result sandbox3d_scene_document_bridge_get_entity(
    const sandbox3d_scene_document_bridge* bridge,
    henka_scene_document_id document_id,
    henka_entity* out_entity)
{
    const size_t index =
        sandbox3d_scene_document_bridge_find_document_index(bridge, document_id);
    if (out_entity != NULL)
    {
        *out_entity = HENKA_INVALID_ENTITY;
    }
    if (index == SIZE_MAX || out_entity == NULL ||
        !henka_scene_is_entity_valid(bridge->scene, bridge->bindings[index].entity))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_entity = bridge->bindings[index].entity;
    return HENKA_SUCCESS;
}

static bool sandbox3d_scene_document_bridge_vec3_equal(
    henka_vec3 left,
    henka_vec3 right)
{
    return left.x == right.x && left.y == right.y && left.z == right.z;
}

static bool sandbox3d_scene_document_bridge_vec4_equal(
    henka_vec4 left,
    henka_vec4 right)
{
    return left.x == right.x && left.y == right.y &&
        left.z == right.z && left.w == right.w;
}

bool sandbox3d_scene_document_bridge_material_scalars_equal(
    const henka_material* left,
    const henka_material* right)
{
    return left != NULL && right != NULL &&
        left->type == right->type &&
        left->base_color_uv_set == right->base_color_uv_set &&
        left->normal_uv_set == right->normal_uv_set &&
        left->metallic_roughness_uv_set == right->metallic_roughness_uv_set &&
        left->occlusion_uv_set == right->occlusion_uv_set &&
        left->emissive_uv_set == right->emissive_uv_set &&
        left->transmission_uv_set == right->transmission_uv_set &&
        left->thickness_uv_set == right->thickness_uv_set &&
        sandbox3d_scene_document_bridge_vec4_equal(left->base_color, right->base_color) &&
        left->metallic == right->metallic &&
        left->roughness == right->roughness &&
        sandbox3d_scene_document_bridge_vec3_equal(left->emissive_color, right->emissive_color) &&
        left->emissive_strength == right->emissive_strength &&
        left->specular_factor == right->specular_factor &&
        sandbox3d_scene_document_bridge_vec3_equal(left->specular_color, right->specular_color) &&
        left->ior == right->ior &&
        left->transmission == right->transmission &&
        left->thickness == right->thickness &&
        left->attenuation_distance == right->attenuation_distance &&
        sandbox3d_scene_document_bridge_vec3_equal(left->attenuation_color, right->attenuation_color) &&
        left->subsurface == right->subsurface &&
        sandbox3d_scene_document_bridge_vec3_equal(left->subsurface_color, right->subsurface_color) &&
        left->normal_scale == right->normal_scale &&
        left->occlusion_strength == right->occlusion_strength &&
        left->clearcoat == right->clearcoat &&
        left->clearcoat_roughness == right->clearcoat_roughness &&
        left->alpha_cutoff == right->alpha_cutoff &&
        left->alpha_mode == right->alpha_mode &&
        left->use_texture == right->use_texture &&
        left->use_lighting == right->use_lighting &&
        left->depth_test == right->depth_test &&
        left->double_sided == right->double_sided &&
        left->cast_shadows == right->cast_shadows &&
        left->receive_shadows == right->receive_shadows &&
        sandbox3d_scene_document_bridge_vec3_equal(left->sheen_color, right->sheen_color) &&
        left->sheen_roughness == right->sheen_roughness;
}

henka_result sandbox3d_scene_document_bridge_overlay_material(
    const henka_scene_document_renderer* renderer,
    henka_material* in_out_material)
{
    if (renderer == NULL || in_out_material == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    in_out_material->type = renderer->material_type;
    in_out_material->base_color_uv_set = renderer->base_color_uv_set;
    in_out_material->normal_uv_set = renderer->normal_uv_set;
    in_out_material->metallic_roughness_uv_set = renderer->metallic_roughness_uv_set;
    in_out_material->occlusion_uv_set = renderer->occlusion_uv_set;
    in_out_material->emissive_uv_set = renderer->emissive_uv_set;
    in_out_material->transmission_uv_set = renderer->transmission_uv_set;
    in_out_material->thickness_uv_set = renderer->thickness_uv_set;
    in_out_material->base_color = renderer->base_color;
    in_out_material->metallic = renderer->metallic;
    in_out_material->roughness = renderer->roughness;
    in_out_material->emissive_color = renderer->emissive;
    in_out_material->emissive_strength = renderer->emissive_strength;
    in_out_material->specular_factor = renderer->specular_factor;
    in_out_material->specular_color = renderer->specular_color;
    in_out_material->ior = renderer->ior;
    in_out_material->transmission = renderer->transmission;
    in_out_material->thickness = renderer->thickness;
    in_out_material->attenuation_distance = renderer->attenuation_distance;
    in_out_material->attenuation_color = renderer->attenuation_color;
    in_out_material->subsurface = renderer->subsurface;
    in_out_material->subsurface_color = renderer->subsurface_color;
    in_out_material->normal_scale = renderer->normal_scale;
    in_out_material->occlusion_strength = renderer->occlusion_strength;
    in_out_material->clearcoat = renderer->clearcoat;
    in_out_material->clearcoat_roughness = renderer->clearcoat_roughness;
    in_out_material->alpha_cutoff = renderer->alpha_cutoff;
    in_out_material->alpha_mode = renderer->alpha_mode;
    in_out_material->use_texture = renderer->use_texture;
    in_out_material->use_lighting = renderer->use_lighting;
    in_out_material->depth_test = renderer->depth_test;
    in_out_material->double_sided = renderer->double_sided;
    in_out_material->cast_shadows = renderer->cast_shadows;
    in_out_material->receive_shadows = renderer->receive_shadows;
    in_out_material->sheen_color = renderer->sheen_color;
    in_out_material->sheen_roughness = renderer->sheen_roughness;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_scene_document_bridge_apply_project_texture_overrides(
    henka_asset_manager* assets, const char* root,
    const henka_scene_document_renderer* renderer,
    henka_material* in_out_material)
{
    if (renderer == NULL || in_out_material == NULL ||
        (renderer->texture_descriptor_mask & ~renderer->texture_override_mask) != 0U ||
        (renderer->texture_override_mask & ~HENKA_SCENE_DOCUMENT_TEXTURE_OVERRIDE_KNOWN_MASK) != 0U)
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_material candidate = *in_out_material;
    const struct { uint32_t bit; henka_texture** slot; } slots[] = {
        {HENKA_SCENE_DOCUMENT_TEXTURE_OVERRIDE_BASE_COLOR, &candidate.base_color_texture},
        {HENKA_SCENE_DOCUMENT_TEXTURE_OVERRIDE_NORMAL, &candidate.normal_texture},
        {HENKA_SCENE_DOCUMENT_TEXTURE_OVERRIDE_METALLIC_ROUGHNESS, &candidate.metallic_roughness_texture},
        {HENKA_SCENE_DOCUMENT_TEXTURE_OVERRIDE_OCCLUSION, &candidate.occlusion_texture},
        {HENKA_SCENE_DOCUMENT_TEXTURE_OVERRIDE_EMISSIVE, &candidate.emissive_texture},
        {HENKA_SCENE_DOCUMENT_TEXTURE_OVERRIDE_TRANSMISSION, &candidate.transmission_texture},
        {HENKA_SCENE_DOCUMENT_TEXTURE_OVERRIDE_THICKNESS, &candidate.thickness_texture},
    };
    for (size_t i = 0U; i < sizeof(slots) / sizeof(slots[0]); ++i)
    {
        if ((renderer->texture_override_mask & slots[i].bit) == 0U) continue;
        const char* path = henka_scene_document_renderer_texture_path(renderer, slots[i].bit);
        henka_texture* texture = NULL;
        if (path == NULL || (!path[0] && (renderer->texture_descriptor_mask & slots[i].bit)))
            return HENKA_ERROR_INVALID_ARGUMENT;
        if (path[0] != '\0')
        {
            if (assets == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
            const henka_texture_descriptor descriptor = (renderer->texture_descriptor_mask & slots[i].bit)
                ? renderer->texture_descriptors[i] : henka_texture_descriptor_default_color();
            const henka_result result = henka_assets_load_project_texture(assets, strncmp(path,"runtime/",8U)==0 ? NULL : root,
                path, &descriptor, &texture);
            if (result != HENKA_SUCCESS) return result;
        }
        *slots[i].slot = texture;
        if (slots[i].bit == HENKA_SCENE_DOCUMENT_TEXTURE_OVERRIDE_BASE_COLOR)
            candidate.use_texture = texture != NULL;
    }
    *in_out_material = candidate;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_scene_document_bridge_apply_texture_overrides(
    henka_asset_manager* assets, const henka_scene_document_renderer* renderer,
    henka_material* in_out_material)
{
    return sandbox3d_scene_document_bridge_apply_project_texture_overrides(
        assets, NULL, renderer, in_out_material);
}

static henka_result sandbox3d_scene_document_bridge_build_object_update(
    const sandbox3d_scene_document_bridge* bridge,
    henka_scene_document_id document_id,
    const henka_scene_document_object* object,
    henka_entity* out_entity,
    henka_scene_entity_presentation_update* out_update)
{
    henka_material previous_material;
    henka_material material = henka_material_default();
    const henka_material_asset* material_asset = NULL;
    bool material_changed = false;

    if (out_entity != NULL)
    {
        *out_entity = HENKA_INVALID_ENTITY;
    }
    if (out_update != NULL)
    {
        *out_update = (henka_scene_entity_presentation_update){0};
    }
    if (bridge == NULL || object == NULL || (object->sprite2d.enabled || object->tilemap2d.enabled || object->light2d.kind!=HENKA_DOCUMENT_LIGHT2D_NONE) || out_entity == NULL ||
        out_update == NULL || object->id != document_id || bridge->play_locked ||
        sandbox3d_scene_document_bridge_get_entity(
            bridge, document_id, out_entity) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (object->physics.shape==HENKA_PHYSICS_SHAPE_TRIANGLE_MESH &&
        object->source.native_metadata_path[0])
    {
        sandbox3d_native_scene_metadata decoded={0};
        henka_settings* metadata=NULL;
        if (!bridge->project_root[0]) return HENKA_ERROR_INVALID_ARGUMENT;
        const henka_result validation=sandbox3d_scene_metadata_load(
            bridge->project_root,object,&metadata,&decoded);
        sandbox3d_scene_metadata_destroy(&decoded);
        henka_settings_destroy(metadata);
        if (validation!=HENKA_SUCCESS) return validation;
    }
    if (henka_scene_get_entity_material(
            bridge->scene,
            *out_entity,
            &previous_material) != HENKA_SUCCESS ||
        henka_scene_get_entity_material_asset(
            bridge->scene,
            *out_entity,
            &material_asset) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (object->renderer.material_override && material_asset == NULL &&
        (previous_material.base_color_texture != NULL ||
            previous_material.normal_texture != NULL ||
            previous_material.metallic_roughness_texture != NULL ||
            previous_material.occlusion_texture != NULL ||
            previous_material.emissive_texture != NULL ||
            previous_material.transmission_texture != NULL ||
            previous_material.thickness_texture != NULL ||
            previous_material.terrain_layers_enabled))
    {
        /* An inline document cannot reconstruct borrowed texture or terrain
         * layer resources. Reject instead of silently retaining a second
         * authority from the previous runtime material. */
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    henka_entity proxy=HENKA_INVALID_ENTITY;
    if(object->interaction.proxy_parent_id!=HENKA_INVALID_SCENE_DOCUMENT_ID)
    {
        henka_entity actual_parent=HENKA_INVALID_ENTITY,desired=HENKA_INVALID_ENTITY;
        if(object->interaction.enabled || object->interaction.proxy_parent_id!=object->parent_id ||
           object->interaction.proxy_parent_id==object->id ||
           sandbox3d_scene_document_bridge_get_entity(bridge,object->interaction.proxy_parent_id,&desired)!=HENKA_SUCCESS ||
           henka_scene_get_entity_parent(bridge->scene,*out_entity,&actual_parent)!=HENKA_SUCCESS)
            return HENKA_ERROR_INVALID_ARGUMENT;
        if(actual_parent==desired) proxy=desired;
    }
    *out_update = (henka_scene_entity_presentation_update){
        .name = object->name,
        .transform = object->transform,
        .visible = object->visible,
        .renderer_enabled = object->renderer.enabled,
        .interaction = {
            object->interaction.enabled,
            object->interaction.max_distance,
            object->interaction.prompt},
        .apply_material = false,
        .material = material,
        .apply_renderer_enabled = true,
        .apply_interaction_proxy_parent = true,
        .interaction_proxy_parent = proxy};
    if (object->renderer.material_override)
    {
        material = previous_material;
        if (sandbox3d_scene_document_bridge_overlay_material(
                &object->renderer,
                &material) != HENKA_SUCCESS)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        if (sandbox3d_scene_document_bridge_apply_project_texture_overrides(
                bridge->assets, bridge->project_root[0] ? bridge->project_root : NULL,
                &object->renderer,
                &material) != HENKA_SUCCESS)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        out_update->material = material;
        material_changed = !sandbox3d_scene_document_bridge_material_scalars_equal(
            &previous_material,
            &material);
        out_update->apply_material = material_changed;
    }
    return HENKA_SUCCESS;
}

henka_result sandbox3d_scene_document_bridge_apply_object_candidate(
    const sandbox3d_scene_document_bridge* bridge,
    henka_scene_document_id document_id,
    const henka_scene_document_object* object)
{
    henka_scene_entity_presentation_update update;
    henka_entity entity;
    henka_result result =
        sandbox3d_scene_document_bridge_build_object_update(
            bridge,
            document_id,
            object,
            &entity,
            &update);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    return henka_scene_apply_entity_presentation(
        bridge->scene,
        entity,
        &update);
}

henka_result sandbox3d_scene_document_bridge_apply_object(
    const sandbox3d_scene_document_bridge* bridge,
    henka_scene_document_id document_id)
{
    henka_scene_document_object object;

    if (bridge == NULL || bridge->play_locked ||
        sandbox3d_scene_document_bridge_get_object(
            bridge, document_id, &object) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return sandbox3d_scene_document_bridge_apply_object_candidate(
        bridge,
        document_id,
        &object);
}

henka_result sandbox3d_scene_document_bridge_apply_objects(
    const sandbox3d_scene_document_bridge* bridge)
{
    henka_entity* entities = NULL;
    henka_scene_document_object* objects = NULL;
    henka_scene_entity_presentation_update* updates = NULL;
    size_t index;
    henka_result result = HENKA_SUCCESS;

    if (bridge == NULL || bridge->play_locked ||
        sandbox3d_scene_document_bridge_validate(bridge) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (bridge->binding_count == 0U)
    {
        return HENKA_SUCCESS;
    }
    entities = henka_calloc(bridge->binding_count, sizeof(*entities));
    objects = henka_calloc(bridge->binding_count, sizeof(*objects));
    updates = henka_calloc(bridge->binding_count, sizeof(*updates));
    if (entities == NULL || objects == NULL || updates == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }
    for (index = 0U; index < bridge->binding_count; ++index)
    {
        result = henka_scene_document_get_object(
            bridge->document,
            bridge->bindings[index].document_id,
            &objects[index]);
        if (result != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        result = sandbox3d_scene_document_bridge_build_object_update(
            bridge,
            bridge->bindings[index].document_id,
            &objects[index],
            &entities[index],
            &updates[index]);
        if (result != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    result = henka_scene_apply_entity_presentation_batch(
        bridge->scene,
        entities,
        updates,
        bridge->binding_count);

cleanup:
    henka_free(updates);
    henka_free(objects);
    henka_free(entities);
    return result;
}

static henka_result sandbox3d_scene_document_bridge_apply_hierarchy_internal(
    const sandbox3d_scene_document_bridge* bridge,
    henka_scene_document_id override_document_id,
    const henka_scene_document_object* override_object)
{
    henka_scene_document_id* parent_ids = NULL;
    henka_entity* entities = NULL;
    henka_entity* parent_entities = NULL;
    henka_entity* previous_parents = NULL;
    henka_entity* proxy_entities=NULL;
    henka_entity* previous_proxies=NULL;
    henka_scene* candidate_scene = NULL;
    size_t* candidate_applied_order = NULL;
    bool* candidate_applied = NULL;
    size_t candidate_applied_count = 0U;
    size_t* applied_order = NULL;
    bool* applied = NULL;
    size_t applied_count = 0U;
    size_t index;
    size_t binding_count;
    henka_result result = HENKA_SUCCESS;

    if (bridge == NULL || bridge->play_locked ||
        sandbox3d_scene_document_bridge_validate(bridge) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    binding_count = bridge->binding_count;
    if (binding_count == 0U)
    {
        return HENKA_SUCCESS;
    }

    parent_ids = henka_calloc(binding_count, sizeof(*parent_ids));
    entities = henka_calloc(binding_count, sizeof(*entities));
    parent_entities = henka_calloc(binding_count, sizeof(*parent_entities));
    previous_parents = henka_calloc(binding_count, sizeof(*previous_parents));
    proxy_entities=henka_calloc(binding_count,sizeof(*proxy_entities));
    previous_proxies=henka_calloc(binding_count,sizeof(*previous_proxies));
    candidate_applied_order =
        henka_calloc(binding_count, sizeof(*candidate_applied_order));
    candidate_applied = henka_calloc(binding_count, sizeof(*candidate_applied));
    applied_order = henka_calloc(binding_count, sizeof(*applied_order));
    applied = henka_calloc(binding_count, sizeof(*applied));
    if (parent_ids == NULL || entities == NULL || parent_entities == NULL ||
        previous_parents == NULL || proxy_entities==NULL || previous_proxies==NULL ||
        candidate_applied_order == NULL ||
        candidate_applied == NULL || applied_order == NULL || applied == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }

    for (index = 0U; index < binding_count; ++index)
    {
        henka_scene_document_link_info info;
        size_t parent_index;
        entities[index] = bridge->bindings[index].entity;
        if (override_object != NULL &&
            bridge->bindings[index].document_id == override_document_id)
        {
            info=(henka_scene_document_link_info){override_object->id,override_object->parent_id,
                override_object->interaction.proxy_parent_id,override_object->interaction.enabled,false};
        }
        else if (henka_scene_document_get_link_info(
                bridge->document,
                bridge->bindings[index].document_id,
                &info) != HENKA_SUCCESS)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        if (henka_scene_get_entity_parent(
                bridge->scene,
                entities[index],
                &previous_parents[index]) != HENKA_SUCCESS ||
            henka_scene_get_entity_interaction_proxy_parent(bridge->scene,
                entities[index],&previous_proxies[index])!=HENKA_SUCCESS)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        parent_ids[index] = info.parent_id;
        parent_entities[index] = HENKA_INVALID_ENTITY;
        if(info.interaction_proxy_parent_id!=HENKA_INVALID_SCENE_DOCUMENT_ID &&
            (info.interaction_enabled || info.interaction_proxy_parent_id!=info.parent_id ||
             info.interaction_proxy_parent_id==info.id))
        {result=HENKA_ERROR_INVALID_ARGUMENT;goto cleanup;}
        if (parent_ids[index] == HENKA_INVALID_SCENE_DOCUMENT_ID)
        {
            continue;
        }
        parent_index = sandbox3d_scene_document_bridge_find_document_index(
            bridge, parent_ids[index]);
        if (parent_index == SIZE_MAX ||
            !henka_scene_is_entity_valid(
                bridge->scene, bridge->bindings[parent_index].entity))
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        parent_entities[index] = bridge->bindings[parent_index].entity;
        if(info.interaction_proxy_parent_id!=HENKA_INVALID_SCENE_DOCUMENT_ID)
            proxy_entities[index]=parent_entities[index];
    }

    /* Prove the complete parent application on an independent scene first.
     * This makes revision exhaustion, invalid hierarchy state, and any other
     * deterministic parenting failure observable before the live scene is
     * mutated. The clone preserves generation-checked entity handles and
     * borrows the same render resources, so the candidate exercises the same
     * production scene contract. */
    result = henka_scene_clone(bridge->scene, &candidate_scene);
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    result = sandbox3d_scene_document_bridge_apply_hierarchy_links(
        bridge,
        candidate_scene,
        parent_ids,
        entities,
        parent_entities,
        proxy_entities,
        binding_count,
        candidate_applied,
        candidate_applied_order,
        &candidate_applied_count);
    henka_scene_destroy(candidate_scene);
    candidate_scene = NULL;
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }

    result = sandbox3d_scene_document_bridge_apply_hierarchy_links(
        bridge,
        bridge->scene,
        parent_ids,
        entities,
        parent_entities,
        proxy_entities,
        binding_count,
        applied,
        applied_order,
        &applied_count);
    if (result != HENKA_SUCCESS)
    {
        goto rollback;
    }
    goto cleanup;

rollback:
    while (applied_count > 0U)
    {
        const size_t restore_index = applied_order[--applied_count];
        (void)henka_scene_set_entity_interaction_proxy_parent(bridge->scene,
            entities[restore_index],HENKA_INVALID_ENTITY);
        (void)henka_scene_set_entity_parent(bridge->scene,entities[restore_index],
            previous_parents[restore_index],HENKA_SCENE_PARENT_KEEP_WORLD);
        (void)henka_scene_set_entity_interaction_proxy_parent(bridge->scene,
            entities[restore_index],previous_proxies[restore_index]);
    }

cleanup:
    if (candidate_scene != NULL)
    {
        henka_scene_destroy(candidate_scene);
    }
    henka_free(applied);
    henka_free(applied_order);
    henka_free(candidate_applied);
    henka_free(candidate_applied_order);
    henka_free(previous_proxies);
    henka_free(proxy_entities);
    henka_free(previous_parents);
    henka_free(parent_entities);
    henka_free(entities);
    henka_free(parent_ids);
    return result;
}

henka_result sandbox3d_scene_document_bridge_apply_hierarchy(
    const sandbox3d_scene_document_bridge* bridge)
{
    return sandbox3d_scene_document_bridge_apply_hierarchy_internal(
        bridge,
        HENKA_INVALID_SCENE_DOCUMENT_ID,
        NULL);
}

henka_result sandbox3d_scene_document_bridge_apply_hierarchy_candidate(
    const sandbox3d_scene_document_bridge* bridge,
    henka_scene_document_id override_document_id,
    const henka_scene_document_object* override_object)
{
    if (override_object == NULL ||
        override_document_id == HENKA_INVALID_SCENE_DOCUMENT_ID)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return sandbox3d_scene_document_bridge_apply_hierarchy_internal(
        bridge,
        override_document_id,
        override_object);
}

henka_result sandbox3d_scene_document_bridge_sync_object(
    sandbox3d_scene_document_bridge* bridge,
    henka_scene_document_id document_id)
{
    henka_scene_document_object candidate;
    henka_scene_object_info info;
    henka_interaction_desc interaction;
    henka_entity entity;
    henka_entity parent,proxy;
    size_t parent_index;
    int written;

    if (bridge == NULL || bridge->play_locked ||
        sandbox3d_scene_document_bridge_get_bound_object(
            bridge, document_id, &candidate, &entity) != HENKA_SUCCESS ||
        henka_scene_get_entity_info(bridge->scene, entity, &info) != HENKA_SUCCESS ||
        henka_scene_get_entity_interaction(bridge->scene, entity, &interaction) != HENKA_SUCCESS ||
        henka_scene_get_entity_parent(bridge->scene, entity, &parent) != HENKA_SUCCESS ||
        henka_scene_get_entity_interaction_proxy_parent(bridge->scene,entity,&proxy)!=HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    /* Conventional 3D bridge cannot materialize or synchronize authored sprites. */
    if ((candidate.sprite2d.enabled || candidate.tilemap2d.enabled || candidate.light2d.kind!=HENKA_DOCUMENT_LIGHT2D_NONE) || henka_scene_has_entity_sprite2d(bridge->scene,entity))
    {
        return HENKA_ERROR_INVALID_STATE;
    }
    written = snprintf(
        candidate.name,
        sizeof(candidate.name),
        "%s",
        info.name == NULL ? "" : info.name);
    if (written < 0 || (size_t)written >= sizeof(candidate.name))
    {
        return HENKA_ERROR_LIMIT;
    }
    written = snprintf(
        candidate.interaction.prompt,
        sizeof(candidate.interaction.prompt),
        "%s",
        interaction.prompt == NULL ? "" : interaction.prompt);
    if (written < 0 || (size_t)written >= sizeof(candidate.interaction.prompt))
    {
        return HENKA_ERROR_LIMIT;
    }
    candidate.transform = info.transform;
    candidate.visible = info.visible;
    candidate.renderer.enabled = info.renderer_enabled;
    candidate.interaction.enabled = interaction.enabled;
    candidate.interaction.max_distance = interaction.max_distance;
    if (parent == HENKA_INVALID_ENTITY)
    {
        candidate.parent_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    }
    else
    {
        parent_index = sandbox3d_scene_document_bridge_find_entity_index(
            bridge, parent);
        if (parent_index == SIZE_MAX)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        candidate.parent_id = bridge->bindings[parent_index].document_id;
    }
    if(proxy!=HENKA_INVALID_ENTITY && proxy!=parent) return HENKA_ERROR_INVALID_STATE;
    candidate.interaction.proxy_parent_id=proxy==HENKA_INVALID_ENTITY ?
        HENKA_INVALID_SCENE_DOCUMENT_ID:candidate.parent_id;
    return henka_scene_document_set_object(bridge->document, &candidate);
}

henka_result sandbox3d_scene_document_bridge_make_physics_body_desc(
    const sandbox3d_scene_document_bridge* bridge,
    henka_scene_document_id document_id,
    henka_physics_body_desc* out_desc)
{
    henka_scene_document_object object;
    henka_entity entity;
    if (out_desc == NULL ||
        sandbox3d_scene_document_bridge_get_bound_object(
            bridge, document_id, &object, &entity) != HENKA_SUCCESS ||
        !object.physics.enabled)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    memset(out_desc, 0, sizeof(*out_desc));
    out_desc->type = object.physics.body_type;
    out_desc->transform = object.transform;
    out_desc->mass = object.physics.mass;
    out_desc->material = object.physics.material;
    switch (object.physics.shape)
    {
        case HENKA_PHYSICS_SHAPE_SPHERE:
            out_desc->collider = henka_physics_collider_sphere(
                object.physics.sphere_radius);
            break;
        case HENKA_PHYSICS_SHAPE_BOX:
            out_desc->collider = henka_physics_collider_box(
                object.physics.box_half_extents);
            break;
        case HENKA_PHYSICS_SHAPE_ORIENTED_BOX:
            out_desc->collider = henka_physics_collider_oriented_box(
                object.physics.box_half_extents);
            break;
        case HENKA_PHYSICS_SHAPE_CAPSULE:
            out_desc->collider = henka_physics_collider_capsule(
                object.physics.capsule_radius,
                object.physics.capsule_half_height);
            break;
        case HENKA_PHYSICS_SHAPE_PLANE:
        case HENKA_PHYSICS_SHAPE_HEIGHTFIELD:
        default:
            return HENKA_ERROR_INVALID_ARGUMENT;
    }
    out_desc->collider.offset = object.physics.collider_offset;
    out_desc->collider.is_trigger = object.physics.is_trigger;
    out_desc->collider.layer = object.physics.layer;
    out_desc->collider.mask = object.physics.mask;
    out_desc->linked_scene = bridge->scene;
    out_desc->linked_entity = entity;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_scene_document_bridge_create_native_mesh_body(
    const sandbox3d_scene_document_bridge* bridge,
    henka_scene_document_id document_id,
    henka_physics_world* world,
    henka_physics_body_id* out_body)
{
    if (!out_body) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_body=HENKA_INVALID_PHYSICS_BODY_ID;
    henka_scene_document_object object;
    henka_entity entity=HENKA_INVALID_ENTITY;
    if (!world || !bridge || !bridge->project_root[0] ||
        sandbox3d_scene_document_bridge_get_bound_object(bridge,document_id,&object,&entity)!=HENKA_SUCCESS ||
        !object.physics.enabled || object.physics.shape!=HENKA_PHYSICS_SHAPE_TRIANGLE_MESH ||
        !henka_scene_document_native_triangle_collider_eligible(&object))
        return HENKA_ERROR_INVALID_ARGUMENT;
    char* path=NULL;
    henka_authoring_mesh* source=NULL;
    henka_authoring_triangle_geometry geometry={0};
    henka_result result=henka_path_resolve_confined_file(bridge->project_root,object.source.path,false,&path);
    if(result==HENKA_SUCCESS) result=henka_authoring_mesh_load_file_new(path,&source);
    if(result==HENKA_SUCCESS && object.source.native_metadata_path[0])
    {
        sandbox3d_native_scene_metadata decoded={0};
        henka_settings* metadata=NULL;
        result=sandbox3d_scene_metadata_load_mesh(source,bridge->project_root,&object,&metadata,&decoded);
        sandbox3d_scene_metadata_destroy(&decoded);
        henka_settings_destroy(metadata);
    }
    if(result==HENKA_SUCCESS) result=henka_authoring_mesh_export_triangle_geometry(source,&geometry);
    if(result==HENKA_SUCCESS)
    {
        henka_physics_body_desc desc={0};
        desc.type=object.physics.body_type;
        desc.transform=object.transform;
        desc.mass=object.physics.mass;
        desc.material=object.physics.material;
        desc.collider=henka_physics_collider_triangle_mesh(
            geometry.positions,geometry.vertex_count,geometry.indices,geometry.index_count);
        desc.collider.offset=object.physics.collider_offset;
        desc.collider.layer=object.physics.layer;
        desc.collider.mask=object.physics.mask;
        desc.linked_scene=bridge->scene;desc.linked_entity=entity;
        result=henka_physics_body_create(world,&desc,out_body);
    }
    henka_authoring_triangle_geometry_destroy(&geometry);
    henka_authoring_mesh_destroy(source);
    henka_free(path);
    return result;
}

henka_result sandbox3d_scene_document_bridge_create_physics2d_link(
    const sandbox3d_scene_document_bridge* bridge,const henka_world2d* world,
    const henka_world2d_config* config,henka_world2d_scene_link** out_link)
{
    henka_entity entities[HENKA_WORLD2D_MAX_BODIES];
    if (!bridge || !out_link || *out_link ||
        henka_world2d_validate(world,config)!=HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_validate(bridge)!=HENKA_SUCCESS)
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (bridge->play_locked) return HENKA_ERROR_INVALID_STATE;
    for (size_t i=0U;i<world->body_count;++i)
    {
        henka_scene_document_object object;
        henka_result r=sandbox3d_scene_document_bridge_get_bound_object(
            bridge,(henka_scene_document_id)world->bodies[i].id,&object,&entities[i]);
        if (r!=HENKA_SUCCESS) return r;
        if (object.physics.enabled || object.character_controller.enabled ||
            object.parent_id!=HENKA_INVALID_SCENE_DOCUMENT_ID)
            return HENKA_ERROR_INVALID_STATE;
    }
    return henka_world2d_scene_link_create(bridge->scene,entities,world->body_count,world,out_link);
}
