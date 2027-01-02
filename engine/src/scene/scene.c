#include <henka/core.h>
#if defined(HENKA_RUNTIME_HEADLESS)
#include "../runtime_internal.h"
#else
#include "henka_internal.h"
#endif

#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <henka/memory.h>
#include <henka/scene2d_runtime.h>

#include "../core/checked.h"

static bool henka_is_finite_float(float value);

static henka_material_layer henka_material_layer_default(
    henka_vec4 base_color,
    float metallic,
    float roughness,
    float texture_scale_meters)
{
    return (henka_material_layer){
        NULL,
        NULL,
        NULL,
        base_color,
        metallic,
        roughness,
        texture_scale_meters,
        1.0f};
}

static bool henka_scene_render_revision_available(const henka_scene* scene)
{
    return scene != NULL &&
        !scene->destroyed &&
        scene->render_revision != UINT64_MAX &&
        scene->content_revision != UINT64_MAX;
}

static bool henka_scene_camera_revision_available(const henka_scene* scene)
{
    return scene != NULL && !scene->destroyed && scene->render_revision != UINT64_MAX;
}

bool henka_scene_is_destroyed(const henka_scene* scene)
{
    return scene == NULL || scene->destroyed;
}

static void henka_scene_release_if_destroyed(henka_scene* scene)
{
    if (scene != NULL && scene->destroyed &&
        scene->linked_physics_ref_count == 0U &&
        scene->linked_physics2d_owner == NULL &&
        scene->linked_audio_ref_count == 0U)
    {
        henka_free(scene);
    }
}

henka_result henka_scene_acquire_physics_link(henka_scene* scene)
{
    if (scene == NULL || scene->destroyed)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (scene->linked_physics2d_owner != NULL)
    {
        return HENKA_ERROR_INVALID_STATE;
    }
    if (scene->linked_physics_ref_count == SIZE_MAX)
    {
        return HENKA_ERROR_LIMIT;
    }
    ++scene->linked_physics_ref_count;
    return HENKA_SUCCESS;
}

void henka_scene_release_physics_link(henka_scene* scene)
{
    if (scene == NULL || scene->linked_physics_ref_count == 0U)
    {
        return;
    }
    --scene->linked_physics_ref_count;
    henka_scene_release_if_destroyed(scene);
}

henka_result henka_scene_acquire_physics2d_link(henka_scene* scene,const void* owner)
{
    if (scene == NULL || scene->destroyed || owner == NULL)
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (scene->linked_physics_ref_count != 0U || scene->linked_physics2d_owner != NULL)
        return HENKA_ERROR_INVALID_STATE;
    scene->linked_physics2d_owner = owner;
    return HENKA_SUCCESS;
}

void henka_scene_release_physics2d_link(henka_scene* scene,const void* owner)
{
    if (scene == NULL || owner == NULL || scene->linked_physics2d_owner != owner)
        return;
    scene->linked_physics2d_owner = NULL;
    henka_scene_release_if_destroyed(scene);
}

henka_result henka_scene_acquire_audio_link(henka_scene* scene)
{
    if (scene == NULL || scene->destroyed)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (scene->linked_audio_ref_count == SIZE_MAX)
    {
        return HENKA_ERROR_LIMIT;
    }
    ++scene->linked_audio_ref_count;
    return HENKA_SUCCESS;
}

void henka_scene_release_audio_link(henka_scene* scene)
{
    if (scene == NULL || scene->linked_audio_ref_count == 0U)
    {
        return;
    }
    --scene->linked_audio_ref_count;
    henka_scene_release_if_destroyed(scene);
}

static bool henka_scene_bump_render_revision(henka_scene* scene)
{
    if (!henka_scene_render_revision_available(scene))
    {
        return false;
    }
    scene->render_revision += 1U;
    scene->content_revision += 1U;
    return true;
}

/* Caller has already preflighted the content-revision capacity. */
static void henka_scene_publish_visibility(
    henka_scene* scene, henka_scene_entity_record* record, bool visible)
{
    record->visible = visible;
    (void)henka_scene_bump_render_revision(scene);
    record->selection_revision = scene->content_revision;
}

/* Shared render-only revision: camera motion and transient precipitation
 * phase do not change the authoritative surface content revision. */
static bool henka_scene_bump_camera_revision(henka_scene* scene)
{
    if (!henka_scene_camera_revision_available(scene))
    {
        return false;
    }
    scene->render_revision += 1U;
    return true;
}

henka_material henka_material_default(void)
{
    henka_material material;

    material.name = "Material";
    material.type = HENKA_MATERIAL_TYPE_LIT;
    material.shader = NULL;
    material.base_color_texture = NULL;
    material.normal_texture = NULL;
    material.metallic_roughness_texture = NULL;
    material.occlusion_texture = NULL;
    material.emissive_texture = NULL;
    material.base_color_uv_set = 0;
    material.normal_uv_set = 0;
    material.metallic_roughness_uv_set = 0;
    material.occlusion_uv_set = 0;
    material.emissive_uv_set = 0;
    material.transmission_uv_set = 0;
    material.thickness_uv_set = 0;
    material.thickness_texture = NULL;
    material.base_color = (henka_vec4){1.0f, 1.0f, 1.0f, 1.0f};
    material.emissive_color = (henka_vec3){0.0f, 0.0f, 0.0f};
    material.metallic = 0.0f;
    material.roughness = 0.5f;
    material.specular_factor = 1.0f;
    material.specular_color = (henka_vec3){1.0f, 1.0f, 1.0f};
    material.ior = 1.5f;
    material.transmission = 0.0f;
    material.transmission_texture = NULL;
    material.thickness = 0.0f;
    material.attenuation_distance = 10000.0f;
    material.attenuation_color = (henka_vec3){1.0f, 1.0f, 1.0f};
    material.subsurface = 0.0f;
    material.subsurface_color = (henka_vec3){1.0f, 1.0f, 1.0f};
    material.normal_scale = 1.0f;
    material.occlusion_strength = 1.0f;
    material.emissive_strength = 0.0f;
    material.clearcoat = 0.0f;
    material.clearcoat_roughness = 0.2f;
    material.sheen_color = (henka_vec3){0.0f, 0.0f, 0.0f};
    material.sheen_roughness = 0.5f;
    material.terrain_layers_enabled = false;
    material.terrain_layers[0] = henka_material_layer_default(
        (henka_vec4){0.22f, 0.38f, 0.10f, 1.0f}, 0.0f, 0.92f, 4.0f);
    material.terrain_layers[1] = henka_material_layer_default(
        (henka_vec4){0.34f, 0.17f, 0.07f, 1.0f}, 0.0f, 0.98f, 3.0f);
    material.terrain_layers[2] = henka_material_layer_default(
        (henka_vec4){0.34f, 0.37f, 0.40f, 1.0f}, 0.0f, 0.82f, 5.0f);
    material.terrain_layers[3] = henka_material_layer_default(
        (henka_vec4){0.68f, 0.70f, 0.72f, 1.0f}, 0.0f, 0.70f, 6.0f);
    material.alpha_cutoff = 0.5f;
    material.use_texture = false;
    material.use_lighting = true;
    material.depth_test = true;
    material.alpha_mode = HENKA_MATERIAL_ALPHA_OPAQUE;
    material.double_sided = false;
    material.cast_shadows = true;
    material.receive_shadows = true;
    return material;
}

henka_material henka_material_terrain_default(void)
{
    henka_material material = henka_material_default();
    material.name = "Terrain PBR";
    material.terrain_layers_enabled = true;
    return material;
}

henka_material henka_material_particle_scatter_default(void)
{
    henka_material material=henka_material_default();
    material.name="Particle Scatter";
    material.type=HENKA_MATERIAL_TYPE_PARTICLE_SCATTER;
    material.alpha_mode=HENKA_MATERIAL_ALPHA_BLENDED;
    material.double_sided=true;
    material.cast_shadows=false;
    material.specular_factor=0.0f;
    return material;
}

henka_material henka_material_neutral_thin_glass_default(void)
{
    henka_material material=henka_material_default();
    material.name="Neutral Thin Glass";
    material.type=HENKA_MATERIAL_TYPE_NEUTRAL_THIN_GLASS;
    material.base_color=(henka_vec4){1.0f,1.0f,1.0f,1.0f};
    material.ior=1.52f;
    material.roughness=0.045f;
    material.specular_factor=1.0f;
    material.specular_color=(henka_vec3){1.0f,1.0f,1.0f};
    material.alpha_mode=HENKA_MATERIAL_ALPHA_BLENDED;
    material.double_sided=true;
    material.cast_shadows=false;
    material.receive_shadows=false;
    return material;
}

henka_scene_environment_desc henka_scene_environment_default(void)
{
    henka_scene_environment_desc environment = {0};

    environment.ground_color = (henka_vec3){0.035f, 0.045f, 0.065f};
    environment.horizon_color = (henka_vec3){0.16f, 0.19f, 0.24f};
    environment.zenith_color = (henka_vec3){0.055f, 0.08f, 0.14f};
    environment.intensity = 1.5f;
    environment.hdr_texture = NULL;
    environment.hdr_rotation = 0.0f;
    environment.mode = HENKA_SCENE_ENVIRONMENT_GRADIENT;
    environment.atmosphere = (henka_scene_atmosphere_desc){
        0.32f, 0.08f, 0.76f, 1.0f, 2.2f, 0.04f, 8.0f, 6360.0f,
        {0.20f, 0.24f, 0.18f}, 1.0f};
    environment.sun = (henka_scene_sun_desc){
        true, true, {-0.4f, -1.0f, -0.2f}, {1.0f, 0.96f, 0.90f}, 3.0f, 0.00465f};
    environment.moon = (henka_scene_moon_desc){
        true, false, {0.4f, 1.0f, 0.2f}, {0.52f, 0.62f, 1.0f}, 0.10f, 0.0045f};
    environment.stars = (henka_scene_stars_desc){true, 0.08f, 0.0f};
    environment.time_of_day_hours = 12.0f;
    environment.day_length_seconds = 600.0f;
    environment.time_scale = 1.0f;
    environment.time_of_day_enabled = false;
    return environment;
}

henka_scene_render_settings henka_scene_render_settings_default(void)
{
    return (henka_scene_render_settings){
        henka_vec3_normalize((henka_vec3){-0.4f, -1.0f, -0.2f}),
        {1.0f, 0.96f, 0.90f},
        3.0f,
        {0.16f, 0.18f, 0.22f},
        {false, HENKA_SCENE_FOG_LINEAR, {0.16f, 0.19f, 0.24f}, 8.0f, 80.0f, 0.0f}};
}

henka_scene_render_resources henka_scene_render_resources_default(void)
{
    henka_scene_render_resources resources;

    memset(&resources, 0, sizeof(resources));
    return resources;
}

const char* henka_scene_environment_preset_get_label(
    henka_scene_environment_preset preset)
{
    switch (preset)
    {
        case HENKA_SCENE_ENVIRONMENT_PRESET_GOLDEN_HOUR:
            return "Golden Hour";
        case HENKA_SCENE_ENVIRONMENT_PRESET_MOONLIT_NIGHT:
            return "Moonlit Night";
        case HENKA_SCENE_ENVIRONMENT_PRESET_ALIEN_HAZE:
            return "Alien Haze";
        case HENKA_SCENE_ENVIRONMENT_PRESET_CLEAR_MIDDAY:
            return "Clear Midday";
        case HENKA_SCENE_ENVIRONMENT_PRESET_COUNT:
        default:
            return "Unknown";
    }
}

const char* henka_material_type_get_label(henka_material_type type)
{
    switch (type)
    {
        case HENKA_MATERIAL_TYPE_UNLIT:
            return "Unlit";
        case HENKA_MATERIAL_TYPE_VERTEX_COLOR:
            return "Vertex Color";
        case HENKA_MATERIAL_TYPE_PROCEDURAL_RESERVED:
            return "Reserved Procedural";
        case HENKA_MATERIAL_TYPE_NEUTRAL_THIN_GLASS:
            return "Neutral Thin Glass";
        case HENKA_MATERIAL_TYPE_PARTICLE_SCATTER:
            return "Particle Scatter";
        case HENKA_MATERIAL_TYPE_LIT:
        default:
            return "Lit";
    }
}

#if defined(HENKA_RUNTIME_HEADLESS)
static bool henka_material_texture_matches(
    const henka_texture* texture,
    henka_texture_usage usage,
    henka_texture_color_space color_space)
{
    (void)texture;
    (void)usage;
    (void)color_space;
    return true;
}

static bool henka_material_color_texture_matches(const henka_texture* texture)
{
    (void)texture;
    return true;
}
#else
static bool henka_material_texture_matches(
    const henka_texture* texture,
    henka_texture_usage usage,
    henka_texture_color_space color_space)
{
    henka_texture_info info;

    if (texture == NULL)
    {
        return true;
    }
    if (henka_texture_get_info(texture, &info) != HENKA_SUCCESS ||
        !info.backend_ready || info.usage != usage || info.color_space != color_space)
    {
        return false;
    }
    return true;
}

static bool henka_material_color_texture_matches(const henka_texture* texture)
{
    henka_texture_info info;

    if (texture == NULL)
    {
        return true;
    }
    if (henka_texture_get_info(texture, &info) != HENKA_SUCCESS ||
        !info.backend_ready || info.usage != HENKA_TEXTURE_USAGE_COLOR ||
        (info.color_space != HENKA_TEXTURE_COLOR_SPACE_SRGB &&
            info.color_space != HENKA_TEXTURE_COLOR_SPACE_LINEAR))
    {
        return false;
    }
    return true;
}
#endif

henka_result henka_material_validate_values(const henka_material* material)
{
    if (material == NULL ||
        material->type < HENKA_MATERIAL_TYPE_LIT ||
        (material->type > HENKA_MATERIAL_TYPE_VERTEX_COLOR &&
            material->type != HENKA_MATERIAL_TYPE_PARTICLE_SCATTER &&
            material->type != HENKA_MATERIAL_TYPE_NEUTRAL_THIN_GLASS) ||
        !henka_is_finite_float(material->base_color.x) ||
        !henka_is_finite_float(material->base_color.y) ||
        !henka_is_finite_float(material->base_color.z) ||
        !henka_is_finite_float(material->base_color.w) ||
        !henka_is_finite_float(material->emissive_color.x) ||
        !henka_is_finite_float(material->emissive_color.y) ||
        !henka_is_finite_float(material->emissive_color.z) ||
        !henka_is_finite_float(material->metallic) ||
        !henka_is_finite_float(material->roughness) ||
        !henka_is_finite_float(material->specular_factor) ||
        !henka_is_finite_float(material->specular_color.x) ||
        !henka_is_finite_float(material->specular_color.y) ||
        !henka_is_finite_float(material->specular_color.z) ||
        !henka_is_finite_float(material->ior) ||
        !henka_is_finite_float(material->transmission) ||
        !henka_is_finite_float(material->thickness) ||
        !henka_is_finite_float(material->attenuation_distance) ||
        !henka_is_finite_float(material->attenuation_color.x) ||
        !henka_is_finite_float(material->attenuation_color.y) ||
        !henka_is_finite_float(material->attenuation_color.z) ||
        !henka_is_finite_float(material->subsurface) ||
        !henka_is_finite_float(material->subsurface_color.x) ||
        !henka_is_finite_float(material->subsurface_color.y) ||
        !henka_is_finite_float(material->subsurface_color.z) ||
        !henka_is_finite_float(material->normal_scale) ||
        !henka_is_finite_float(material->occlusion_strength) ||
        !henka_is_finite_float(material->emissive_strength) ||
        !henka_is_finite_float(material->clearcoat) ||
        !henka_is_finite_float(material->clearcoat_roughness) ||
        !henka_is_finite_float(material->sheen_color.x) ||
        !henka_is_finite_float(material->sheen_color.y) ||
        !henka_is_finite_float(material->sheen_color.z) ||
        !henka_is_finite_float(material->sheen_roughness) ||
        !henka_is_finite_float(material->alpha_cutoff) ||
        material->base_color.x < 0.0f || material->base_color.x > 1.0f ||
        material->base_color.y < 0.0f || material->base_color.y > 1.0f ||
        material->base_color.z < 0.0f || material->base_color.z > 1.0f ||
        material->base_color.w < 0.0f || material->base_color.w > 1.0f ||
        material->emissive_color.x < 0.0f || material->emissive_color.y < 0.0f ||
        material->emissive_color.z < 0.0f || material->emissive_color.x > 1.0f ||
        material->emissive_color.y > 1.0f || material->emissive_color.z > 1.0f ||
        material->metallic < 0.0f ||
        material->metallic > 1.0f || material->roughness < 0.045f ||
        material->roughness > 1.0f || material->normal_scale < 0.0f ||
        material->specular_factor < 0.0f || material->specular_factor > 1.0f ||
        material->specular_color.x < 0.0f || material->specular_color.x > 1.0f ||
        material->specular_color.y < 0.0f || material->specular_color.y > 1.0f ||
        material->specular_color.z < 0.0f || material->specular_color.z > 1.0f ||
        material->ior < 1.0f || material->ior > 3.0f ||
        material->transmission < 0.0f || material->transmission > 1.0f ||
        material->thickness < 0.0f || material->thickness > 1.0f ||
        material->attenuation_distance <= 0.0f || material->attenuation_distance > 1000000.0f ||
        material->attenuation_color.x < 0.0f || material->attenuation_color.x > 1.0f ||
        material->attenuation_color.y < 0.0f || material->attenuation_color.y > 1.0f ||
        material->attenuation_color.z < 0.0f || material->attenuation_color.z > 1.0f ||
        material->subsurface < 0.0f || material->subsurface > 1.0f ||
        material->subsurface_color.x < 0.0f || material->subsurface_color.x > 1.0f ||
        material->subsurface_color.y < 0.0f || material->subsurface_color.y > 1.0f ||
        material->subsurface_color.z < 0.0f || material->subsurface_color.z > 1.0f ||
        material->normal_scale > 4.0f || material->occlusion_strength < 0.0f ||
        material->occlusion_strength > 1.0f || material->emissive_strength < 0.0f ||
        material->emissive_strength > 100.0f || material->alpha_cutoff < 0.0f ||
        material->alpha_cutoff > 1.0f ||
        material->base_color_uv_set < 0 || material->base_color_uv_set > 1 ||
        material->normal_uv_set < 0 || material->normal_uv_set > 1 ||
        material->metallic_roughness_uv_set < 0 || material->metallic_roughness_uv_set > 1 ||
        material->occlusion_uv_set < 0 || material->occlusion_uv_set > 1 ||
        material->emissive_uv_set < 0 || material->emissive_uv_set > 1 ||
        material->transmission_uv_set < 0 || material->transmission_uv_set > 1 ||
        material->clearcoat < 0.0f || material->clearcoat > 1.0f ||
        material->clearcoat_roughness < 0.045f || material->clearcoat_roughness > 1.0f ||
        material->sheen_color.x < 0.0f || material->sheen_color.x > 1.0f ||
        material->sheen_color.y < 0.0f || material->sheen_color.y > 1.0f ||
        material->sheen_color.z < 0.0f || material->sheen_color.z > 1.0f ||
        material->sheen_roughness < 0.045f || material->sheen_roughness > 1.0f ||
        material->alpha_mode > HENKA_MATERIAL_ALPHA_BLENDED)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if(material->type==HENKA_MATERIAL_TYPE_PARTICLE_SCATTER &&
        (!material->use_lighting || !material->depth_test || !material->double_sided ||
         material->cast_shadows || material->alpha_mode!=HENKA_MATERIAL_ALPHA_BLENDED ||
         material->terrain_layers_enabled || material->metallic!=0.0f ||
         material->specular_factor!=0.0f || material->emissive_strength!=0.0f ||
         material->transmission!=0.0f || material->thickness!=0.0f || material->subsurface!=0.0f ||
         material->clearcoat!=0.0f || material->sheen_color.x!=0.0f ||
         material->sheen_color.y!=0.0f || material->sheen_color.z!=0.0f ||
         material->normal_texture || material->metallic_roughness_texture ||
         material->occlusion_texture || material->emissive_texture ||
         material->transmission_texture || material->thickness_texture))
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (material->type==HENKA_MATERIAL_TYPE_NEUTRAL_THIN_GLASS &&
        (!material->use_lighting || !material->depth_test || !material->double_sided ||
         material->cast_shadows || material->receive_shadows ||
         material->alpha_mode!=HENKA_MATERIAL_ALPHA_BLENDED ||
         material->base_color.x!=1.0f || material->base_color.y!=1.0f || material->base_color.z!=1.0f ||
         material->metallic!=0.0f || material->roughness!=0.045f ||
         material->specular_factor!=1.0f || material->specular_color.x!=1.0f ||
         material->specular_color.y!=1.0f || material->specular_color.z!=1.0f ||
         material->emissive_strength!=0.0f || material->transmission!=0.0f ||
         material->thickness!=0.0f || material->subsurface!=0.0f || material->clearcoat!=0.0f ||
         material->sheen_color.x!=0.0f || material->sheen_color.y!=0.0f || material->sheen_color.z!=0.0f ||
         material->terrain_layers_enabled || material->use_texture || material->base_color_texture ||
         material->normal_texture || material->metallic_roughness_texture || material->occlusion_texture ||
         material->emissive_texture || material->transmission_texture || material->thickness_texture))
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (material->terrain_layers_enabled)
    {
        size_t layer_index;
        for (layer_index = 0U; layer_index < HENKA_MATERIAL_TERRAIN_LAYER_COUNT; ++layer_index)
        {
            const henka_material_layer* layer = &material->terrain_layers[layer_index];
            if (!henka_is_finite_float(layer->base_color.x) ||
                !henka_is_finite_float(layer->base_color.y) ||
                !henka_is_finite_float(layer->base_color.z) ||
                !henka_is_finite_float(layer->base_color.w) ||
                !henka_is_finite_float(layer->metallic) ||
                !henka_is_finite_float(layer->roughness) ||
                !henka_is_finite_float(layer->texture_scale_meters) ||
                !henka_is_finite_float(layer->normal_scale) ||
                layer->base_color.x < 0.0f || layer->base_color.x > 1.0f ||
                layer->base_color.y < 0.0f || layer->base_color.y > 1.0f ||
                layer->base_color.z < 0.0f || layer->base_color.z > 1.0f ||
                layer->base_color.w < 0.0f || layer->base_color.w > 1.0f ||
                layer->metallic < 0.0f || layer->metallic > 1.0f ||
                layer->roughness < 0.045f || layer->roughness > 1.0f ||
                layer->texture_scale_meters <= 0.0f || layer->texture_scale_meters > 4096.0f ||
                layer->normal_scale < 0.0f || layer->normal_scale > 4.0f)
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
        }
    }
    return HENKA_SUCCESS;
}

bool henka_material_terrain_layers_equal(const henka_material* left, const henka_material* right)
{
    if (!left || !right || left->terrain_layers_enabled != right->terrain_layers_enabled)
        return false;
    if (!left->terrain_layers_enabled) return true;
    for (size_t i = 0U; i < HENKA_MATERIAL_TERRAIN_LAYER_COUNT; ++i)
    {
        const henka_material_layer* a = &left->terrain_layers[i];
        const henka_material_layer* b = &right->terrain_layers[i];
        if (a->base_color_texture != b->base_color_texture || a->normal_texture != b->normal_texture ||
            a->metallic_roughness_texture != b->metallic_roughness_texture ||
            a->base_color.x != b->base_color.x || a->base_color.y != b->base_color.y ||
            a->base_color.z != b->base_color.z || a->base_color.w != b->base_color.w ||
            a->metallic != b->metallic || a->roughness != b->roughness ||
            a->texture_scale_meters != b->texture_scale_meters || a->normal_scale != b->normal_scale)
            return false;
    }
    return true;
}

henka_result henka_material_validate(const henka_material* material)
{
    if (henka_material_validate_values(material) != HENKA_SUCCESS ||
#if !defined(HENKA_RUNTIME_HEADLESS)
        material->shader == NULL ||
        (material->type==HENKA_MATERIAL_TYPE_PARTICLE_SCATTER &&
            !material->shader->supports_particle_scattering) ||
        (material->type==HENKA_MATERIAL_TYPE_NEUTRAL_THIN_GLASS &&
            !material->shader->supports_neutral_thin_glass) ||
#endif
        (!material->use_texture && material->base_color_texture != NULL) ||
        (material->use_texture && material->base_color_texture == NULL) ||
        !henka_material_color_texture_matches(material->base_color_texture) ||
        !henka_material_texture_matches(material->normal_texture, HENKA_TEXTURE_USAGE_NORMAL, HENKA_TEXTURE_COLOR_SPACE_LINEAR) ||
        !henka_material_texture_matches(material->metallic_roughness_texture, HENKA_TEXTURE_USAGE_METALLIC_ROUGHNESS, HENKA_TEXTURE_COLOR_SPACE_LINEAR) ||
        !henka_material_texture_matches(material->occlusion_texture, HENKA_TEXTURE_USAGE_OCCLUSION, HENKA_TEXTURE_COLOR_SPACE_LINEAR) ||
        !henka_material_texture_matches(material->emissive_texture, HENKA_TEXTURE_USAGE_EMISSIVE, HENKA_TEXTURE_COLOR_SPACE_SRGB) ||
        !henka_material_texture_matches(material->transmission_texture, HENKA_TEXTURE_USAGE_GENERIC_DATA, HENKA_TEXTURE_COLOR_SPACE_LINEAR) ||
        !henka_material_texture_matches(material->thickness_texture, HENKA_TEXTURE_USAGE_GENERIC_DATA, HENKA_TEXTURE_COLOR_SPACE_LINEAR))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (material->terrain_layers_enabled)
    {
        size_t layer_index;
        for (layer_index = 0U; layer_index < HENKA_MATERIAL_TERRAIN_LAYER_COUNT; ++layer_index)
        {
            const henka_material_layer* layer = &material->terrain_layers[layer_index];
            if (!henka_material_color_texture_matches(layer->base_color_texture) ||
                !henka_material_texture_matches(layer->normal_texture, HENKA_TEXTURE_USAGE_NORMAL, HENKA_TEXTURE_COLOR_SPACE_LINEAR) ||
                !henka_material_texture_matches(layer->metallic_roughness_texture, HENKA_TEXTURE_USAGE_METALLIC_ROUGHNESS, HENKA_TEXTURE_COLOR_SPACE_LINEAR))
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
        }
    }
    return HENKA_SUCCESS;
}

henka_result henka_material_describe(const henka_material* material, char* buffer, size_t buffer_size)
{
    const char* material_name;
    int written;

    if (material == NULL || buffer == NULL || buffer_size == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    material_name = (material->name != NULL && material->name[0] != '\0') ? material->name : "Material";
    written = snprintf(
        buffer,
        buffer_size,
        "%s | %s | %s%s | M %.2f R %.2f",
        material_name,
        henka_material_type_get_label(material->type),
        material->use_texture ? "Texture" : "Color",
        material->use_lighting ? " | Lit" : " | Unlit",
        material->metallic,
        material->roughness);
    if (written < 0 || (size_t)written >= buffer_size)
    {
        buffer[buffer_size - 1U] = '\0';
        return HENKA_ERROR_UNKNOWN;
    }

    return HENKA_SUCCESS;
}

#define HENKA_ENTITY_SLOT_MASK \
    ((((henka_entity)1U) << HENKA_SCENE_ENTITY_SLOT_BITS) - (henka_entity)1U)
#define HENKA_ENTITY_GENERATION_SHIFT HENKA_SCENE_ENTITY_SLOT_BITS
#define HENKA_ENTITY_GENERATION_MASK \
    (UINT64_MAX >> HENKA_ENTITY_GENERATION_SHIFT)

static henka_entity henka_scene_make_entity(
    size_t index,
    uint64_t generation)
{
    const henka_entity slot = (henka_entity)index + (henka_entity)1U;

    if (index >= HENKA_SCENE_ENTITY_SLOT_CAPACITY ||
        slot == HENKA_INVALID_ENTITY ||
        slot > HENKA_ENTITY_SLOT_MASK ||
        generation == 0U ||
        generation > HENKA_ENTITY_GENERATION_MASK)
    {
        return HENKA_INVALID_ENTITY;
    }

    return ((henka_entity)generation <<
            HENKA_ENTITY_GENERATION_SHIFT) |
        slot;
}

static bool henka_scene_decode_entity(
    henka_entity entity,
    size_t* out_index,
    uint64_t* out_generation)
{
    const henka_entity slot = entity & HENKA_ENTITY_SLOT_MASK;
    const uint64_t generation =
        (uint64_t)(entity >> HENKA_ENTITY_GENERATION_SHIFT);

    if (out_index != NULL)
    {
        *out_index = 0U;
    }
    if (out_generation != NULL)
    {
        *out_generation = 0U;
    }

    if (entity == HENKA_INVALID_ENTITY ||
        slot == HENKA_INVALID_ENTITY ||
        generation == 0U ||
        out_index == NULL ||
        out_generation == NULL)
    {
        return false;
    }

    *out_index = (size_t)(slot - (henka_entity)1U);
    *out_generation = generation;
    return true;
}

static void henka_scene_advance_entity_generation(
    henka_scene_entity_record* record)
{
    if (record == NULL)
    {
        return;
    }

    record->generation =
        (record->generation + 1U) &
        HENKA_ENTITY_GENERATION_MASK;
    if (record->generation == 0U)
    {
        record->generation = 1U;
    }
}

static henka_scene_entity_record* henka_scene_get_entity_record(
    henka_scene* scene,
    henka_entity entity)
{
    uint64_t generation;
    size_t index;

    if (scene == NULL ||
        scene->destroyed ||
        !henka_scene_decode_entity(
            entity,
            &index,
            &generation) ||
        index >= scene->entity_capacity)
    {
        return NULL;
    }

    if (!scene->entities[index].active ||
        scene->entities[index].generation != generation)
    {
        return NULL;
    }

    return &scene->entities[index];
}

static henka_result henka_scene_duplicate_text(const char* value, char** out_copy)
{
    size_t allocation_size;
    char* copy;
    size_t length;

    if (out_copy == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    *out_copy = NULL;
    if (value == NULL)
    {
        return HENKA_SUCCESS;
    }

    if (!henka_checked_c_string_length(value, HENKA_MAX_SCENE_TEXT_BYTES, &length) ||
        !henka_checked_size_add(length, 1U, &allocation_size))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    copy = henka_malloc(allocation_size);
    if (copy == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    memcpy(copy, value, allocation_size);
    *out_copy = copy;
    return HENKA_SUCCESS;
}

static bool henka_scene_double_fits_float(double value)
{
    return isfinite(value) && value >= -(double)FLT_MAX && value <= (double)FLT_MAX;
}

static bool henka_scene_try_transform_bounds(
    henka_bounds local_bounds,
    henka_transform transform,
    henka_bounds* out_world_bounds)
{
    double center_x;
    double center_y;
    double center_z;
    double extent_x;
    double extent_y;
    double extent_z;
    double scaled_center_x;
    double scaled_center_y;
    double scaled_center_z;
    double scaled_extent_x;
    double scaled_extent_y;
    double scaled_extent_z;
    henka_mat4 rotation;

    if (out_world_bounds == NULL)
    {
        return false;
    }

    *out_world_bounds = (henka_bounds){{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}};
    rotation = henka_mat4_rotation(transform.rotation);
    scaled_center_x = (double)local_bounds.center.x * (double)transform.scale.x;
    scaled_center_y = (double)local_bounds.center.y * (double)transform.scale.y;
    scaled_center_z = (double)local_bounds.center.z * (double)transform.scale.z;
    scaled_extent_x = fabs((double)local_bounds.extents.x * (double)transform.scale.x);
    scaled_extent_y = fabs((double)local_bounds.extents.y * (double)transform.scale.y);
    scaled_extent_z = fabs((double)local_bounds.extents.z * (double)transform.scale.z);

    center_x = (double)transform.position.x +
        (double)rotation.m[0] * scaled_center_x +
        (double)rotation.m[4] * scaled_center_y +
        (double)rotation.m[8] * scaled_center_z;
    center_y = (double)transform.position.y +
        (double)rotation.m[1] * scaled_center_x +
        (double)rotation.m[5] * scaled_center_y +
        (double)rotation.m[9] * scaled_center_z;
    center_z = (double)transform.position.z +
        (double)rotation.m[2] * scaled_center_x +
        (double)rotation.m[6] * scaled_center_y +
        (double)rotation.m[10] * scaled_center_z;
    extent_x =
        fabs((double)rotation.m[0]) * scaled_extent_x +
        fabs((double)rotation.m[4]) * scaled_extent_y +
        fabs((double)rotation.m[8]) * scaled_extent_z;
    extent_y =
        fabs((double)rotation.m[1]) * scaled_extent_x +
        fabs((double)rotation.m[5]) * scaled_extent_y +
        fabs((double)rotation.m[9]) * scaled_extent_z;
    extent_z =
        fabs((double)rotation.m[2]) * scaled_extent_x +
        fabs((double)rotation.m[6]) * scaled_extent_y +
        fabs((double)rotation.m[10]) * scaled_extent_z;

    if (!henka_scene_double_fits_float(center_x) ||
        !henka_scene_double_fits_float(center_y) ||
        !henka_scene_double_fits_float(center_z) ||
        !henka_scene_double_fits_float(extent_x) ||
        !henka_scene_double_fits_float(extent_y) ||
        !henka_scene_double_fits_float(extent_z) ||
        !henka_scene_double_fits_float(center_x - extent_x) ||
        !henka_scene_double_fits_float(center_x + extent_x) ||
        !henka_scene_double_fits_float(center_y - extent_y) ||
        !henka_scene_double_fits_float(center_y + extent_y) ||
        !henka_scene_double_fits_float(center_z - extent_z) ||
        !henka_scene_double_fits_float(center_z + extent_z))
    {
        return false;
    }

    out_world_bounds->center = (henka_vec3){
        (float)center_x,
        (float)center_y,
        (float)center_z};
    out_world_bounds->extents = (henka_vec3){
        (float)extent_x,
        (float)extent_y,
        (float)extent_z};
    return true;
}

static const float g_henka_scene_minimum_scale_magnitude = 0.01f;

static bool henka_is_finite_float(float value)
{
    return isfinite(value) != 0;
}

static bool henka_scale_component_is_valid(float value)
{
    return henka_is_finite_float(value) &&
        fabsf(value) >= g_henka_scene_minimum_scale_magnitude;
}

static bool henka_scale_vector_is_valid(henka_vec3 value)
{
    return henka_scale_component_is_valid(value.x) &&
        henka_scale_component_is_valid(value.y) &&
        henka_scale_component_is_valid(value.z);
}

static bool henka_scene_vec3_is_finite(henka_vec3 value)
{
    return henka_is_finite_float(value.x) &&
        henka_is_finite_float(value.y) &&
        henka_is_finite_float(value.z);
}

henka_result henka_scene_render_settings_validate(
    const henka_scene_render_settings* settings)
{
    float direction_length;
    if (settings == NULL ||
        !henka_scene_vec3_is_finite(settings->light_direction) ||
        !henka_scene_vec3_is_finite(settings->light_color) ||
        !henka_scene_vec3_is_finite(settings->ambient_color) ||
        !henka_is_finite_float(settings->light_intensity) ||
        settings->light_color.x < 0.0f || settings->light_color.x > 1.0f ||
        settings->light_color.y < 0.0f || settings->light_color.y > 1.0f ||
        settings->light_color.z < 0.0f || settings->light_color.z > 1.0f ||
        settings->light_intensity < 0.0f || settings->light_intensity > 10000.0f ||
        settings->ambient_color.x < 0.0f || settings->ambient_color.x > 16.0f ||
        settings->ambient_color.y < 0.0f || settings->ambient_color.y > 16.0f ||
        settings->ambient_color.z < 0.0f || settings->ambient_color.z > 16.0f ||
        settings->fog.mode < HENKA_SCENE_FOG_LINEAR ||
        settings->fog.mode > HENKA_SCENE_FOG_EXPONENTIAL_SQUARED ||
        !henka_scene_vec3_is_finite(settings->fog.color) ||
        !henka_is_finite_float(settings->fog.start_distance) ||
        !henka_is_finite_float(settings->fog.end_distance) ||
        !henka_is_finite_float(settings->fog.density) ||
        settings->fog.color.x < 0.0f || settings->fog.color.x > 16.0f ||
        settings->fog.color.y < 0.0f || settings->fog.color.y > 16.0f ||
        settings->fog.color.z < 0.0f || settings->fog.color.z > 16.0f ||
        settings->fog.start_distance < 0.0f || settings->fog.start_distance > 65536.0f ||
        settings->fog.end_distance <= settings->fog.start_distance ||
        settings->fog.end_distance > 65536.0f ||
        settings->fog.density < 0.0f || settings->fog.density > 1.0f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    direction_length = henka_vec3_length(settings->light_direction);
    return direction_length > 0.000001f ? HENKA_SUCCESS : HENKA_ERROR_INVALID_ARGUMENT;
}

static bool henka_scene_bounds_are_valid(henka_bounds bounds)
{
    return henka_scene_vec3_is_finite(bounds.center) &&
        henka_scene_vec3_is_finite(bounds.extents) &&
        bounds.extents.x >= 0.0f &&
        bounds.extents.y >= 0.0f &&
        bounds.extents.z >= 0.0f;
}

static bool henka_scene_transform_equal(
    henka_transform left,
    henka_transform right)
{
    return left.position.x == right.position.x &&
        left.position.y == right.position.y &&
        left.position.z == right.position.z &&
        left.rotation.x == right.rotation.x &&
        left.rotation.y == right.rotation.y &&
        left.rotation.z == right.rotation.z &&
        left.rotation.w == right.rotation.w &&
        left.scale.x == right.scale.x &&
        left.scale.y == right.scale.y &&
        left.scale.z == right.scale.z;
}

static bool henka_scene_material_is_valid(henka_material material)
{
    return henka_material_validate(&material) == HENKA_SUCCESS;
}

static bool henka_transform_is_valid(henka_transform transform)
{
    return henka_is_finite_float(transform.position.x) &&
        henka_is_finite_float(transform.position.y) &&
        henka_is_finite_float(transform.position.z) &&
        henka_is_finite_float(transform.rotation.x) &&
        henka_is_finite_float(transform.rotation.y) &&
        henka_is_finite_float(transform.rotation.z) &&
        henka_is_finite_float(transform.rotation.w) &&
        (henka_scale_vector_is_valid(transform.scale) ||
            henka_scene2d_transform_decode(&transform,
                &(henka_scene2d_transform){0}) == HENKA_SUCCESS);
}

henka_result henka_scene_transform_validate(henka_transform transform)
{
    return henka_transform_is_valid(transform) ? HENKA_SUCCESS : HENKA_ERROR_INVALID_ARGUMENT;
}

static henka_transform henka_transform_sanitize(henka_transform transform)
{
    transform.rotation = henka_quat_normalize(transform.rotation);
    return transform;
}

bool henka_scene_ray_intersects_bounds(henka_ray ray, henka_bounds bounds,
    float maximum_distance, float* out_distance)
{
    const float origins[] = {ray.origin.x, ray.origin.y, ray.origin.z};
    const float directions[] = {ray.direction.x, ray.direction.y, ray.direction.z};
    const float centers[] = {bounds.center.x, bounds.center.y, bounds.center.z};
    const float extents[] = {bounds.extents.x, bounds.extents.y, bounds.extents.z};
    double near_distance = 0.0;
    double far_distance = maximum_distance;

    /* Even a shallow ray can enter the slab before the target. Widen
     * before subtracting and dividing to avoid intermediate overflow. */
    for (size_t axis = 0; axis < 3; ++axis)
    {
        const double origin = origins[axis];
        const double direction = directions[axis];
        const double minimum = (double)centers[axis] - extents[axis];
        const double maximum = (double)centers[axis] + extents[axis];
        if (direction == 0.0)
        {
            if (origin < minimum || origin > maximum) return false;
            continue;
        }
        const double a = (minimum - origin) / direction;
        const double b = (maximum - origin) / direction;
        const double entry = a < b ? a : b;
        const double exit_distance = a > b ? a : b;
        if (entry > near_distance) near_distance = entry;
        if (exit_distance < far_distance) far_distance = exit_distance;
        if (near_distance > far_distance) return false;
    }
    if (out_distance != NULL) *out_distance = (float)near_distance;
    return true;
}

static const henka_scene_entity_record* henka_scene_get_entity_record_const(const henka_scene* scene, henka_entity entity)
{
    return henka_scene_get_entity_record((henka_scene*)scene, entity);
}

static bool henka_scene_transform_scale_is_uniform(henka_transform transform)
{
    const float tolerance = 0.00001f;
    const float scale_x = fabsf(transform.scale.x);
    const float scale_y = fabsf(transform.scale.y);
    const float scale_z = fabsf(transform.scale.z);
    const float maximum = fmaxf(scale_x, fmaxf(scale_y, scale_z));

    return henka_transform_is_valid(transform) &&
        fabsf(scale_x - scale_y) <= tolerance * fmaxf(1.0f, maximum) &&
        fabsf(scale_x - scale_z) <= tolerance * fmaxf(1.0f, maximum);
}

henka_result henka_scene_parent_transform_validate(henka_transform transform)
{
    return henka_scene_transform_scale_is_uniform(transform)
        ? HENKA_SUCCESS : HENKA_ERROR_INVALID_ARGUMENT;
}

static henka_transform henka_scene_compose_hierarchy_transform(
    henka_transform parent,
    henka_transform local)
{
    henka_transform result;

    result.position = henka_vec3_add(
        parent.position,
        henka_quat_rotate_vec3(
            parent.rotation,
            (henka_vec3){
                local.position.x * parent.scale.x,
                local.position.y * parent.scale.y,
                local.position.z * parent.scale.z}));
    result.rotation = henka_quat_normalize(
        henka_quat_multiply(parent.rotation, local.rotation));
    result.scale = (henka_vec3){
        parent.scale.x * local.scale.x,
        parent.scale.y * local.scale.y,
        parent.scale.z * local.scale.z};
    return result;
}

static bool henka_scene_try_world_to_local_transform(
    henka_transform parent,
    henka_transform world,
    henka_transform* out_local)
{
    henka_quat inverse_rotation;
    henka_vec3 offset;
    henka_vec3 unrotated_offset;
    henka_transform local;

    if (out_local == NULL || !henka_transform_is_valid(parent) ||
        !henka_transform_is_valid(world) ||
        !henka_scene_transform_scale_is_uniform(parent) ||
        parent.scale.x == 0.0f || parent.scale.y == 0.0f || parent.scale.z == 0.0f)
    {
        return false;
    }

    inverse_rotation = (henka_quat){
        -parent.rotation.x,
        -parent.rotation.y,
        -parent.rotation.z,
        parent.rotation.w};
    offset = henka_vec3_subtract(world.position, parent.position);
    unrotated_offset = henka_quat_rotate_vec3(inverse_rotation, offset);
    local.position = (henka_vec3){
        unrotated_offset.x / parent.scale.x,
        unrotated_offset.y / parent.scale.y,
        unrotated_offset.z / parent.scale.z};
    local.rotation = henka_quat_normalize(
        henka_quat_multiply(inverse_rotation, world.rotation));
    local.scale = (henka_vec3){
        world.scale.x / parent.scale.x,
        world.scale.y / parent.scale.y,
        world.scale.z / parent.scale.z};
    if (!henka_transform_is_valid(local))
    {
        return false;
    }

    *out_local = local;
    return true;
}

static henka_scene_children* henka_scene_child_list(henka_scene* scene, henka_entity parent)
{
    if (parent == HENKA_INVALID_ENTITY) return &scene->roots;
    return &henka_scene_get_entity_record(scene, parent)->children;
}

static const henka_scene_children* henka_scene_child_list_const(
    const henka_scene* scene, henka_entity parent)
{
    const henka_scene_entity_record* record;
    if (scene == NULL || scene->destroyed) return NULL;
    if (parent == HENKA_INVALID_ENTITY) return &scene->roots;
    record = henka_scene_get_entity_record_const(scene, parent);
    return record == NULL ? NULL : &record->children;
}

/* These helpers are called only for validated live handles, during the
 * non-fallible publication phase of creation, reparenting or destruction. */
static void henka_scene_unlink_child(henka_scene* scene, henka_scene_entity_record* record)
{
    henka_scene_children* list = henka_scene_child_list(scene, record->parent);
    if (record->previous_sibling == HENKA_INVALID_ENTITY)
        list->first = record->next_sibling;
    else
        henka_scene_get_entity_record(scene, record->previous_sibling)->next_sibling = record->next_sibling;
    if (record->next_sibling == HENKA_INVALID_ENTITY)
        list->last = record->previous_sibling;
    else
        henka_scene_get_entity_record(scene, record->next_sibling)->previous_sibling = record->previous_sibling;
    --list->count;
    record->previous_sibling = HENKA_INVALID_ENTITY;
    record->next_sibling = HENKA_INVALID_ENTITY;
}

static void henka_scene_link_child(
    henka_scene* scene, henka_entity entity, henka_scene_entity_record* record, henka_entity parent)
{
    henka_scene_children* list = henka_scene_child_list(scene, parent);
    henka_entity previous = list->last;
    henka_entity next = HENKA_INVALID_ENTITY;

    /* New high slots append immediately. A reused lower slot is inserted
     * in canonical slot order, preserving the existing public enumeration. */
    while (previous != HENKA_INVALID_ENTITY &&
        (previous & HENKA_ENTITY_SLOT_MASK) > (entity & HENKA_ENTITY_SLOT_MASK))
    {
        next = previous;
        previous = henka_scene_get_entity_record(scene, previous)->previous_sibling;
    }
    record->parent = parent;
    record->previous_sibling = previous;
    record->next_sibling = next;
    if (previous == HENKA_INVALID_ENTITY) list->first = entity;
    else henka_scene_get_entity_record(scene, previous)->next_sibling = entity;
    if (next == HENKA_INVALID_ENTITY) list->last = entity;
    else henka_scene_get_entity_record(scene, next)->previous_sibling = entity;
    ++list->count;
}

static int henka_scene_compare_entity_slots(const void* left, const void* right)
{
    const henka_entity a = *(const henka_entity*)left & HENKA_ENTITY_SLOT_MASK;
    const henka_entity b = *(const henka_entity*)right & HENKA_ENTITY_SLOT_MASK;
    return a < b ? -1 : a > b ? 1 : 0;
}

henka_result henka_scene_collect_subtree(
    const henka_scene* scene, henka_entity root, henka_entity** out_entities, size_t* out_count)
{
    henka_entity* entities = NULL;
    size_t capacity = 0U;
    size_t count = 0U;
    size_t index;
    henka_result result = HENKA_SUCCESS;

    if (out_entities == NULL || out_count == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_entities = NULL;
    *out_count = 0U;
    if (henka_scene_get_entity_record_const(scene, root) == NULL)
        return HENKA_ERROR_INVALID_ARGUMENT;
    capacity = scene->entity_count < 8U ? scene->entity_count : 8U;
    if (capacity == 0U || capacity > SIZE_MAX / sizeof(*entities))
        return HENKA_ERROR_LIMIT;
    entities = henka_malloc(capacity * sizeof(*entities));
    if (entities == NULL) return HENKA_ERROR_OUT_OF_MEMORY;
    entities[count++] = root;
    /* Breadth-first collection visits each member and adjacency edge once.
     * The same vector is the queue; no separate traversal allocation. */
    for (index = 0U; index < count; ++index)
    {
        const henka_scene_entity_record* record = henka_scene_get_entity_record_const(scene, entities[index]);
        henka_entity child;
        size_t seen = 0U;
        if (record == NULL)
        {
            result = HENKA_ERROR_INVALID_STATE;
            goto failed;
        }
        child = record->children.first;
        while (child != HENKA_INVALID_ENTITY)
        {
            const henka_scene_entity_record* member = henka_scene_get_entity_record_const(scene, child);
            if (member == NULL || member->parent != entities[index] ||
                seen >= record->children.count || count >= scene->entity_count)
            {
                result = HENKA_ERROR_INVALID_STATE;
                goto failed;
            }
            if (count == capacity)
            {
                size_t next;
                henka_entity* grown;
                if (!henka_checked_array_capacity(capacity, count + 1U, capacity,
                    sizeof(*entities), scene->entity_count, &next))
                {
                    result = HENKA_ERROR_LIMIT;
                    goto failed;
                }
                grown = henka_realloc(entities, next * sizeof(*entities));
                if (grown == NULL)
                {
                    result = HENKA_ERROR_OUT_OF_MEMORY;
                    goto failed;
                }
                entities = grown;
                capacity = next;
            }
            entities[count++] = child;
            ++seen;
            child = member->next_sibling;
        }
        if (seen != record->children.count)
        {
            result = HENKA_ERROR_INVALID_STATE;
            goto failed;
        }
    }
    qsort(entities, count, sizeof(*entities), henka_scene_compare_entity_slots);
    for (index = 1U; index < count; ++index)
        if (henka_scene_compare_entity_slots(&entities[index - 1U], &entities[index]) == 0)
        {
            result = HENKA_ERROR_INVALID_STATE;
            goto failed;
        }
    *out_entities = entities;
    *out_count = count;
    return HENKA_SUCCESS;

failed:
    henka_free(entities);
    return result;
}

static bool henka_scene_parent_chain_allows(
    const henka_scene* scene,
    henka_entity child,
    henka_entity parent)
{
    size_t depth;
    henka_entity cursor;

    if (scene == NULL) return false;
    cursor = parent;
    for (depth = 0U; depth < scene->entity_count; ++depth)
    {
        const henka_scene_entity_record* record;

        if (cursor == HENKA_INVALID_ENTITY)
        {
            return true;
        }
        if (cursor == child)
        {
            return false;
        }
        record = henka_scene_get_entity_record_const(scene, cursor);
        if (record == NULL)
        {
            return false;
        }
        cursor = record->parent;
    }
    return cursor == HENKA_INVALID_ENTITY;
}

static henka_sprite2d_item henka_scene_sprite2d_item(
    const henka_scene_entity_record* record, henka_entity entity,
    const henka_scene_sprite2d* sprite);

static bool henka_scene_world_transform_is_valid(
    const henka_scene_entity_record* record, henka_entity entity,
    henka_transform world, bool validate_current_sprite)
{
    henka_bounds world_bounds;
    if (!henka_transform_is_valid(world) ||
        (record->has_local_bounds &&
         !henka_scene_try_transform_bounds(record->local_bounds, world, &world_bounds)))
        return false;
    if (validate_current_sprite && record->has_sprite2d)
    {
        henka_sprite2d_item item = henka_scene_sprite2d_item(record, entity, &record->sprite2d);
        item.world = world;
        if (henka_sprite2d_validate_item(&item) != HENKA_SUCCESS) return false;
    }
    return true;
}

/* Validation grows scratch only as needed. Commit traverses the same topology
 * using already reserved storage and therefore cannot allocate. The inline
 * array is an optimization for shallow hierarchies, not a depth quota. */
static henka_result henka_scene_walk_hierarchy_subtree(
    henka_scene* scene,
    henka_entity entity,
    henka_transform world,
    bool apply)
{
    henka_scene_hierarchy_frame inline_frames[16];
    henka_scene_hierarchy_frame* frames;
    size_t capacity;
    size_t depth = 1U;
    size_t visited = 0U;

    if (scene == NULL || scene->entity_count == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    frames = scene->hierarchy_frames != NULL
        ? scene->hierarchy_frames : inline_frames;
    capacity = scene->hierarchy_frames != NULL
        ? scene->hierarchy_frame_capacity
        : sizeof(inline_frames) / sizeof(inline_frames[0]);
    frames[0] = (henka_scene_hierarchy_frame){entity, world, 0U, false};

    while (depth != 0U)
    {
        henka_scene_hierarchy_frame* frame = &frames[depth - 1U];
        bool pushed = false;

        if (!frame->entered)
        {
            henka_scene_entity_record* record =
                henka_scene_get_entity_record(scene, frame->entity);
            if (record == NULL || visited >= scene->entity_count)
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
            ++visited;
            if (apply)
            {
                record->transform = frame->world;
            }
            else
            {
                if (!henka_scene_world_transform_is_valid(
                        record, frame->entity, frame->world, true))
                {
                    return HENKA_ERROR_INVALID_ARGUMENT;
                }
            }
            frame->next_child = record->children.first;
            frame->entered = true;
        }

        if (frame->next_child != HENKA_INVALID_ENTITY)
        {
            const henka_entity child_entity = frame->next_child;
            const henka_scene_entity_record* child = henka_scene_get_entity_record_const(scene, child_entity);
            henka_scene_hierarchy_frame next;
            if (child == NULL || child->parent != frame->entity)
                return HENKA_ERROR_INVALID_ARGUMENT;
            frame->next_child = child->next_sibling;
            if (depth >= scene->entity_count ||
                (!apply && !henka_scene_transform_scale_is_uniform(frame->world)))
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
            next = (henka_scene_hierarchy_frame){
                child_entity,
                henka_scene_compose_hierarchy_transform(frame->world, child->local_transform),
                0U, false};
            if (depth == capacity)
            {
                size_t next_capacity;
                size_t bytes;
                henka_scene_hierarchy_frame* grown;
                const bool using_inline = frames == inline_frames;
                if (apply ||
                    !henka_checked_array_capacity(capacity, depth + 1U, capacity,
                        sizeof(*frames), SIZE_MAX, &next_capacity) ||
                    !henka_checked_size_multiply(next_capacity, sizeof(*frames), &bytes))
                {
                    return HENKA_ERROR_LIMIT;
                }
                grown = henka_realloc(scene->hierarchy_frames, bytes);
                if (grown == NULL)
                {
                    return HENKA_ERROR_OUT_OF_MEMORY;
                }
                if (using_inline)
                {
                    memcpy(grown, inline_frames, depth * sizeof(*frames));
                }
                scene->hierarchy_frames = grown;
                scene->hierarchy_frame_capacity = next_capacity;
                frames = grown;
                capacity = next_capacity;
            }
            frames[depth++] = next;
            pushed = true;
        }
        if (!pushed)
        {
            --depth;
        }
    }
    return HENKA_SUCCESS;
}

static henka_result henka_scene_validate_hierarchy_subtree(
    henka_scene* scene,
    henka_entity entity,
    henka_transform world)
{
    return henka_scene_walk_hierarchy_subtree(scene, entity, world, false);
}

static void henka_scene_apply_hierarchy_subtree(
    henka_scene* scene,
    henka_entity entity,
    henka_transform world)
{
    (void)henka_scene_walk_hierarchy_subtree(scene, entity, world, true);
}

static bool henka_scene_presentation_text_equal(
    const char* left,
    const char* right)
{
    return strcmp(left == NULL ? "" : left, right == NULL ? "" : right) == 0;
}

static bool henka_scene_presentation_transform_equal(
    henka_transform left,
    henka_transform right)
{
    return henka_scene_transform_equal(left, right);
}

static bool henka_scene_interaction_proxy_valid(const henka_scene* scene,
    const henka_scene_entity_record* record, bool enabled, henka_entity parent)
{
    if(parent==HENKA_INVALID_ENTITY) return true;
    if(enabled || record->parent!=parent || (record->flags&HENKA_SCENE_ENTITY_FLAG_HELPER)!=0U)
        return false;
    const henka_scene_entity_record* owner=henka_scene_get_entity_record_const(scene,parent);
    return owner!=NULL && (owner->flags&HENKA_SCENE_ENTITY_FLAG_HELPER)==0U;
}

henka_result henka_scene_apply_entity_presentation(
    henka_scene* scene,
    henka_entity entity,
    const henka_scene_entity_presentation_update* update)
{
    henka_scene_entity_record* record;
    const henka_scene_entity_record* parent_record;
    henka_transform sanitized_transform;
    henka_transform local_transform;
    henka_bounds world_bounds;
    char* new_name = NULL;
    char* new_prompt = NULL;
    char* new_material_name = NULL;
    bool name_changed;
    bool transform_changed;
    bool visible_changed;
    bool renderer_enabled_changed;
    bool interaction_changed;
    bool material_changed;
    uint64_t mutation_count;
    henka_result result;

    if (scene == NULL || update == NULL ||
        (record = henka_scene_get_entity_record(scene, entity)) == NULL ||
        !henka_transform_is_valid(update->transform) ||
        !henka_is_finite_float(update->interaction.max_distance) ||
        update->interaction.max_distance < 0.0f ||
        (update->apply_interaction_proxy_parent &&
            !henka_scene_interaction_proxy_valid(scene,record,update->interaction.enabled,update->interaction_proxy_parent)) ||
        (!update->apply_interaction_proxy_parent && update->interaction.enabled &&
            record->interaction_proxy_parent!=HENKA_INVALID_ENTITY))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (update->apply_material && !henka_scene_material_is_valid(update->material))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    sanitized_transform = henka_transform_sanitize(update->transform);
    name_changed = !henka_scene_presentation_text_equal(
        record->name,
        update->name);
    transform_changed = !henka_scene_presentation_transform_equal(
        record->transform,
        sanitized_transform);
    visible_changed = record->visible != update->visible;
    renderer_enabled_changed = update->apply_renderer_enabled &&
        record->renderer_enabled != update->renderer_enabled;
    interaction_changed =
        (update->apply_interaction_proxy_parent && record->interaction_proxy_parent!=update->interaction_proxy_parent) ||
        record->interaction.enabled != update->interaction.enabled ||
        record->interaction.max_distance != update->interaction.max_distance ||
        !henka_scene_presentation_text_equal(
            record->interaction.prompt,
            update->interaction.prompt);
    material_changed = update->apply_material;
    local_transform = sanitized_transform;

    if (transform_changed)
    {
        if (record->has_local_bounds &&
            !henka_scene_try_transform_bounds(
                record->local_bounds,
                sanitized_transform,
                &world_bounds))
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }

        parent_record = henka_scene_get_entity_record_const(scene, record->parent);
        if (record->parent == HENKA_INVALID_ENTITY)
        {
            local_transform = sanitized_transform;
        }
        else if (parent_record == NULL ||
            !henka_scene_try_world_to_local_transform(
                parent_record->transform,
                sanitized_transform,
                &local_transform))
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        {
            const henka_result hierarchy_result =
                henka_scene_validate_hierarchy_subtree(scene, entity, sanitized_transform);
            if (hierarchy_result != HENKA_SUCCESS)
            {
                return hierarchy_result;
            }
        }
    }

    mutation_count = (transform_changed ? UINT64_C(1) : UINT64_C(0)) +
        (visible_changed ? UINT64_C(1) : UINT64_C(0)) +
        (renderer_enabled_changed ? UINT64_C(1) : UINT64_C(0)) +
        (interaction_changed ? UINT64_C(1) : UINT64_C(0)) +
        (material_changed ? UINT64_C(1) : UINT64_C(0));
    if (mutation_count != 0U &&
        !henka_scene_has_render_revision_capacity(scene, mutation_count))
    {
        return HENKA_ERROR_LIMIT;
    }

    if (name_changed)
    {
        result = henka_scene_duplicate_text(update->name, &new_name);
        if (result != HENKA_SUCCESS)
        {
            return result;
        }
    }
    if (interaction_changed)
    {
        result = henka_scene_duplicate_text(
            update->interaction.prompt,
            &new_prompt);
        if (result != HENKA_SUCCESS)
        {
            henka_free(new_name);
            return result;
        }
    }
    if (material_changed && update->material.name != NULL &&
        update->material.name[0] != '\0')
    {
        result = henka_scene_duplicate_text(
            update->material.name,
            &new_material_name);
        if (result != HENKA_SUCCESS)
        {
            henka_free(new_prompt);
            henka_free(new_name);
            return result;
        }
    }

    /* No operation below this point can fail.  All state that owns heap
     * storage is now ready, and the bounded revision preflight succeeded. */
    if (name_changed)
    {
        henka_free(record->name);
        record->name = new_name;
        new_name = NULL;
    }
    if (transform_changed)
    {
        record->local_transform = local_transform;
        henka_scene_apply_hierarchy_subtree(
            scene,
            entity,
            sanitized_transform);
        (void)henka_scene_bump_render_revision(scene);
    }
    if (visible_changed)
    {
        henka_scene_publish_visibility(scene, record, update->visible);
    }
    if (renderer_enabled_changed)
    {
        record->renderer_enabled = update->renderer_enabled;
        (void)henka_scene_bump_render_revision(scene);
    }
    if (interaction_changed)
    {
        henka_free(record->interaction_prompt);
        record->interaction_prompt = new_prompt;
        new_prompt = NULL;
        record->interaction = update->interaction;
        record->interaction.prompt = record->interaction_prompt;
        if(update->apply_interaction_proxy_parent)
            record->interaction_proxy_parent=update->interaction_proxy_parent;
        (void)henka_scene_bump_render_revision(scene);
    }
    if (material_changed)
    {
        henka_free(record->material_name);
        record->material_name = new_material_name;
        new_material_name = NULL;
        record->material = update->material;
        record->material.name = record->material_name != NULL
            ? record->material_name
            : "Material";
        if (record->material_asset != NULL)
        {
            record->material_asset_overridden = true;
        }
        (void)henka_scene_bump_render_revision(scene);
    }

    henka_free(new_material_name);
    henka_free(new_prompt);
    henka_free(new_name);
    return HENKA_SUCCESS;
}

typedef struct henka_prepared_entity_presentation
{
    henka_scene_entity_record* record;
    henka_entity entity;
    henka_scene_entity_presentation_update update;
    henka_transform sanitized_transform;
    henka_transform local_transform;
    char* new_name;
    char* new_prompt;
    char* new_material_name;
    bool name_changed;
    bool transform_changed;
    bool visible_changed;
    bool renderer_enabled_changed;
    bool interaction_changed;
    bool material_changed;
    bool material_asset_changed;
    bool mesh_changed;
    henka_mesh* mesh;
} henka_prepared_entity_presentation;

static void henka_scene_discard_prepared_entity_presentations(
    henka_prepared_entity_presentation* prepared,
    size_t count)
{
    size_t index;
    if (prepared == NULL)
    {
        return;
    }
    for (index = 0U; index < count; ++index)
    {
        henka_free(prepared[index].new_name);
        henka_free(prepared[index].new_prompt);
        henka_free(prepared[index].new_material_name);
    }
    henka_free(prepared);
}

typedef struct henka_scene_prepared_pose
{
    henka_scene_entity_record* record;
    henka_entity entity;
    henka_transform local;
    henka_transform world;
} henka_scene_prepared_pose;

static int henka_scene_compare_prepared_targets(const void* a, const void* b)
{
    const henka_prepared_entity_presentation* const* x = a;
    const henka_prepared_entity_presentation* const* y = b;
    return ((*x)->entity > (*y)->entity) - ((*x)->entity < (*y)->entity);
}

static henka_prepared_entity_presentation* henka_scene_find_prepared_target(
    henka_prepared_entity_presentation* const* targets, size_t count, henka_entity entity)
{
    size_t lo = 0U, hi = count;
    while (lo < hi)
    {
        const size_t mid = lo + (hi - lo) / 2U;
        if (targets[mid]->entity < entity) lo = mid + 1U;
        else hi = mid;
    }
    return lo < count && targets[lo]->entity == entity ? targets[lo] : NULL;
}

static henka_result henka_scene_append_prepared_pose(
    henka_scene* scene, henka_scene_prepared_pose** poses, size_t* count, size_t* capacity,
    henka_entity entity, const henka_transform* parent_world, bool local_inputs,
    henka_prepared_entity_presentation* const* targets, size_t target_count)
{
    henka_scene_entity_record* record = henka_scene_get_entity_record(scene, entity);
    henka_prepared_entity_presentation* target =
        henka_scene_find_prepared_target(targets, target_count, entity);
    henka_transform local, world;
    if (record == NULL || *count >= scene->entity_count ||
        (parent_world != NULL && !henka_scene_transform_scale_is_uniform(*parent_world)))
        return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_scene_entity_record* old_parent =
        henka_scene_get_entity_record_const(scene, record->parent);
    const bool parent_changed = parent_world != NULL &&
        (old_parent == NULL || !henka_scene_transform_equal(*parent_world, old_parent->transform));
    if (target != NULL && !local_inputs)
    {
        world = target->sanitized_transform;
        if (parent_world == NULL) local = world;
        else if (!parent_changed && henka_scene_transform_equal(world, record->transform))
            local = record->local_transform;
        else if (!henka_scene_try_world_to_local_transform(*parent_world, world, &local))
            return HENKA_ERROR_INVALID_ARGUMENT;
    }
    else
    {
        local = target == NULL ? record->local_transform : target->sanitized_transform;
        if (parent_world == NULL) world = local;
        else if (!parent_changed && henka_scene_transform_equal(local, record->local_transform))
            world = record->transform;
        else world = henka_scene_compose_hierarchy_transform(*parent_world, local);
    }
    if (!henka_transform_is_valid(local) ||
        !henka_scene_world_transform_is_valid(record, entity, world, true))
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (target != NULL)
    {
        target->local_transform = local;
        target->sanitized_transform = world;
        target->transform_changed = !henka_scene_transform_equal(local, record->local_transform) ||
            !henka_scene_transform_equal(world, record->transform);
    }
    if (*count == *capacity)
    {
        size_t next;
        if (!henka_checked_array_capacity(*capacity, *count + 1U, 8U,
                sizeof(**poses), scene->entity_count, &next))
            return HENKA_ERROR_LIMIT;
        henka_scene_prepared_pose* grown = henka_realloc(*poses, next * sizeof(**poses));
        if (grown == NULL) return HENKA_ERROR_OUT_OF_MEMORY;
        *poses = grown;
        *capacity = next;
    }
    (*poses)[(*count)++] = (henka_scene_prepared_pose){record, entity, local, world};
    return HENKA_SUCCESS;
}

static henka_result henka_scene_prepare_batch_poses(
    henka_scene* scene, henka_prepared_entity_presentation* prepared, size_t count,
    bool local_inputs, henka_scene_prepared_pose** out_poses, size_t* out_count)
{
    size_t bytes, capacity = 0U, pose_count = 0U;
    henka_scene_prepared_pose* poses = NULL;
    henka_result result = HENKA_SUCCESS;
    if (!henka_checked_size_multiply(count, sizeof(henka_prepared_entity_presentation*), &bytes))
        return HENKA_ERROR_LIMIT;
    henka_prepared_entity_presentation** targets = henka_malloc(bytes);
    if (targets == NULL) return HENKA_ERROR_OUT_OF_MEMORY;
    for (size_t i = 0U; i < count; ++i) targets[i] = &prepared[i];
    qsort(targets, count, sizeof(*targets), henka_scene_compare_prepared_targets);
    for (size_t i = 1U; i < count; ++i)
        if (targets[i - 1U]->entity == targets[i]->entity)
        { result = HENKA_ERROR_INVALID_ARGUMENT; goto cleanup; }

    /* Only the highest explicitly targeted ancestor starts a traversal.
     * Every descendant is evaluated once against the candidate parent. */
    for (size_t i = 0U; i < count; ++i)
    {
        henka_entity cursor = targets[i]->record->parent;
        const henka_scene_entity_record* parent =
            henka_scene_get_entity_record_const(scene, cursor);
        bool covered = false;
        size_t depth = 0U;
        while (cursor != HENKA_INVALID_ENTITY)
        {
            if (++depth > scene->entity_count)
            { result = HENKA_ERROR_INVALID_STATE; goto cleanup; }
            if (henka_scene_find_prepared_target(targets, count, cursor) != NULL)
            { covered = true; break; }
            const henka_scene_entity_record* ancestor =
                henka_scene_get_entity_record_const(scene, cursor);
            if (ancestor == NULL)
            { result = HENKA_ERROR_INVALID_STATE; goto cleanup; }
            cursor = ancestor->parent;
        }
        if (!covered)
        {
            result = henka_scene_append_prepared_pose(scene, &poses, &pose_count, &capacity,
                targets[i]->entity, parent == NULL ? NULL : &parent->transform,
                local_inputs, targets, count);
            if (result != HENKA_SUCCESS) goto cleanup;
        }
    }
    for (size_t i = 0U; i < pose_count; ++i)
    {
        /* Copy before append may grow the vector. */
        const henka_scene_prepared_pose p = poses[i];
        henka_entity child = p.record->children.first;
        size_t seen = 0U;
        while (child != HENKA_INVALID_ENTITY)
        {
            const henka_scene_entity_record* r = henka_scene_get_entity_record_const(scene, child);
            if (r == NULL || r->parent != p.entity || ++seen > p.record->children.count)
            { result = HENKA_ERROR_INVALID_STATE; goto cleanup; }
            result = henka_scene_append_prepared_pose(scene, &poses, &pose_count, &capacity,
                child, &p.world, local_inputs, targets, count);
            if (result != HENKA_SUCCESS) goto cleanup;
            child = r->next_sibling;
        }
        if (seen != p.record->children.count)
        { result = HENKA_ERROR_INVALID_STATE; goto cleanup; }
    }
    *out_poses = poses;
    *out_count = pose_count;
    poses = NULL;
cleanup:
    henka_free(poses);
    henka_free(targets);
    return result;
}

static henka_result henka_scene_apply_entity_presentation_batch_internal(
    henka_scene* scene,
    const henka_entity* entities,
    const henka_scene_entity_presentation_update* updates,
    const henka_scene_entity_mesh_update* mesh_updates,
    const henka_scene_entity_material_asset_update* material_asset_updates,
    size_t update_count, bool local_inputs)
{
    henka_prepared_entity_presentation* prepared = NULL;
    size_t allocation_size;
    henka_scene_prepared_pose* poses = NULL;
    size_t pose_count = 0U;
    size_t index;
    uint64_t mutation_count = 0U;
    henka_result result = HENKA_SUCCESS;

    if (scene == NULL || entities == NULL || updates == NULL ||
        update_count == 0U ||
        !henka_checked_size_multiply(
            update_count,
            sizeof(*prepared),
            &allocation_size))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    prepared = (henka_prepared_entity_presentation*)henka_calloc(
        update_count,
        sizeof(*prepared));
    if (prepared == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    for (index = 0U; index < update_count; ++index)
    {
        henka_scene_entity_record* record;
        uint64_t update_mutation_count;

        record = henka_scene_get_entity_record(scene, entities[index]);
        if (record == NULL ||
            !henka_transform_is_valid(updates[index].transform) ||
            !henka_is_finite_float(updates[index].interaction.max_distance) ||
            updates[index].interaction.max_distance < 0.0f ||
            (updates[index].apply_interaction_proxy_parent &&
             !henka_scene_interaction_proxy_valid(scene,record,updates[index].interaction.enabled,updates[index].interaction_proxy_parent)) ||
            (!updates[index].apply_interaction_proxy_parent && updates[index].interaction.enabled &&
             record->interaction_proxy_parent!=HENKA_INVALID_ENTITY) ||
            (updates[index].apply_material &&
                !henka_scene_material_is_valid(updates[index].material)) ||
            (material_asset_updates != NULL &&
                material_asset_updates[index].apply_asset &&
                (material_asset_updates[index].asset == NULL ||
                    material_asset_updates[index].revision == 0U ||
                    material_asset_updates[index].overridden ||
                    !henka_scene_material_is_valid(
                        material_asset_updates[index].material))))
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto prepare_failed;
        }
        prepared[index].record = record;
        prepared[index].entity = entities[index];
        prepared[index].update = updates[index];
        prepared[index].sanitized_transform = henka_transform_sanitize(
            updates[index].transform);
        prepared[index].name_changed = !henka_scene_presentation_text_equal(
            record->name,
            updates[index].name);
        prepared[index].visible_changed = record->visible != updates[index].visible;
        prepared[index].renderer_enabled_changed =
            updates[index].apply_renderer_enabled &&
            record->renderer_enabled != updates[index].renderer_enabled;
        prepared[index].interaction_changed =
            (updates[index].apply_interaction_proxy_parent &&
                record->interaction_proxy_parent!=updates[index].interaction_proxy_parent) ||
            record->interaction.enabled != updates[index].interaction.enabled ||
            record->interaction.max_distance !=
                updates[index].interaction.max_distance ||
            !henka_scene_presentation_text_equal(
                record->interaction_prompt,
                updates[index].interaction.prompt);
        prepared[index].material_changed = updates[index].apply_material;
        prepared[index].material_asset_changed =
            material_asset_updates != NULL &&
            material_asset_updates[index].apply_asset &&
            (record->material_asset != material_asset_updates[index].asset ||
                record->material_asset_revision !=
                    material_asset_updates[index].revision ||
                record->material_asset_overridden !=
                    material_asset_updates[index].overridden);
        prepared[index].mesh_changed = mesh_updates != NULL &&
            mesh_updates[index].apply_mesh &&
            record->mesh != mesh_updates[index].mesh;
        prepared[index].mesh = mesh_updates == NULL
            ? NULL
            : mesh_updates[index].mesh;
        prepared[index].local_transform = prepared[index].sanitized_transform;

        update_mutation_count =
            (prepared[index].visible_changed ? UINT64_C(1) : UINT64_C(0)) +
            (prepared[index].renderer_enabled_changed ? UINT64_C(1) : UINT64_C(0)) +
            (prepared[index].interaction_changed ? UINT64_C(1) : UINT64_C(0)) +
            (prepared[index].material_changed ? UINT64_C(1) : UINT64_C(0)) +
            (prepared[index].material_asset_changed ? UINT64_C(1) : UINT64_C(0)) +
            (prepared[index].mesh_changed ? UINT64_C(1) : UINT64_C(0));
        if (update_mutation_count > UINT64_MAX - mutation_count)
        {
            result = HENKA_ERROR_LIMIT;
            goto prepare_failed;
        }
        mutation_count += update_mutation_count;

        if (prepared[index].name_changed)
        {
            result = henka_scene_duplicate_text(
                updates[index].name,
                &prepared[index].new_name);
            if (result != HENKA_SUCCESS)
            {
                goto prepare_failed;
            }
        }
        if (prepared[index].interaction_changed)
        {
            result = henka_scene_duplicate_text(
                updates[index].interaction.prompt,
                &prepared[index].new_prompt);
            if (result != HENKA_SUCCESS)
            {
                goto prepare_failed;
            }
        }
        if (prepared[index].material_changed &&
            updates[index].material.name != NULL &&
            updates[index].material.name[0] != '\0')
        {
            result = henka_scene_duplicate_text(
                updates[index].material.name,
                &prepared[index].new_material_name);
            if (result != HENKA_SUCCESS)
            {
                goto prepare_failed;
            }
        }
    }

    result = henka_scene_prepare_batch_poses(scene, prepared, update_count,
        local_inputs, &poses, &pose_count);
    if (result != HENKA_SUCCESS) goto prepare_failed;
    for (index = 0U; index < update_count; ++index)
    {
        if (prepared[index].transform_changed)
        {
            if (mutation_count == UINT64_MAX)
            { result = HENKA_ERROR_LIMIT; goto prepare_failed; }
            ++mutation_count;
        }
    }

    if (mutation_count != 0U &&
        !henka_scene_has_render_revision_capacity(scene, mutation_count))
    {
        result = HENKA_ERROR_LIMIT;
        goto prepare_failed;
    }

    /* Publish the complete candidate pose graph first; no input-order subtree
     * overwrite and no fallible work during publication. */
    for (index = 0U; index < pose_count; ++index)
    {
        poses[index].record->local_transform = poses[index].local;
        poses[index].record->transform = poses[index].world;
    }
    /* The commit only swaps prepared ownership and updates bounded fields.
     * It performs no allocation and cannot require an allocating rollback. */
    for (index = 0U; index < update_count; ++index)
    {
        henka_prepared_entity_presentation* item = &prepared[index];
        henka_scene_entity_record* record = item->record;

        if (item->name_changed)
        {
            henka_free(record->name);
            record->name = item->new_name;
            item->new_name = NULL;
        }
        if (item->transform_changed)
            (void)henka_scene_bump_render_revision(scene);
        if (item->visible_changed)
        {
            henka_scene_publish_visibility(scene, record, item->update.visible);
        }
        if (item->renderer_enabled_changed)
        {
            record->renderer_enabled = item->update.renderer_enabled;
            (void)henka_scene_bump_render_revision(scene);
        }
        if (item->interaction_changed)
        {
            henka_free(record->interaction_prompt);
            record->interaction_prompt = item->new_prompt;
            item->new_prompt = NULL;
            record->interaction = item->update.interaction;
            record->interaction.prompt = record->interaction_prompt;
            if(item->update.apply_interaction_proxy_parent)
                record->interaction_proxy_parent=item->update.interaction_proxy_parent;
            (void)henka_scene_bump_render_revision(scene);
        }
        if (item->material_changed)
        {
            henka_free(record->material_name);
            record->material_name = item->new_material_name;
            item->new_material_name = NULL;
            record->material = item->update.material;
            record->material.name = record->material_name != NULL
                ? record->material_name
                : "Material";
            if (record->material_asset != NULL)
            {
                record->material_asset_overridden = true;
            }
            (void)henka_scene_bump_render_revision(scene);
        }
        if (item->material_asset_changed)
        {
            const henka_scene_entity_material_asset_update* asset_update =
                &material_asset_updates[index];

            henka_free(record->material_name);
            record->material_name = NULL;
            record->material = asset_update->material;
            record->material.name = asset_update->material.name != NULL &&
                asset_update->material.name[0] != '\0'
                ? asset_update->material.name
                : "Material";
            record->material_asset = asset_update->asset;
            record->material_asset_revision = asset_update->revision;
            record->material_asset_overridden = asset_update->overridden;
            (void)henka_scene_bump_render_revision(scene);
        }
        if (item->mesh_changed)
        {
            record->mesh = item->mesh;
            (void)henka_scene_bump_render_revision(scene);
        }
    }

    henka_free(poses);
    henka_scene_discard_prepared_entity_presentations(prepared, update_count);
    return HENKA_SUCCESS;

prepare_failed:
    henka_free(poses);
    henka_scene_discard_prepared_entity_presentations(prepared, update_count);
    return result;
}

henka_result henka_scene_apply_entity_presentation_batch(
    henka_scene* scene,
    const henka_entity* entities,
    const henka_scene_entity_presentation_update* updates,
    size_t update_count)
{
    return henka_scene_apply_entity_presentation_batch_internal(
        scene, entities, updates, NULL, NULL, update_count, false);
}

static henka_result henka_scene_apply_entity_local_presentation_batch_internal(
    henka_scene* scene,
    const henka_entity* entities,
    const henka_scene_entity_presentation_update* updates,
    const henka_scene_entity_mesh_update* mesh_updates,
    const henka_scene_entity_material_asset_update* material_asset_updates,
    size_t update_count)
{
    return henka_scene_apply_entity_presentation_batch_internal(
        scene, entities, updates, mesh_updates, material_asset_updates, update_count, true);
}

henka_result henka_scene_apply_entity_local_presentation_batch(
    henka_scene* scene,
    const henka_entity* entities,
    const henka_scene_entity_presentation_update* updates,
    size_t update_count)
{
    return henka_scene_apply_entity_local_presentation_batch_internal(
        scene, entities, updates, NULL, NULL, update_count);
}

henka_result henka_scene_apply_entity_local_mesh_refresh_batch(
    henka_scene* scene,
    const henka_entity* entities,
    const henka_scene_entity_presentation_update* updates,
    const henka_scene_entity_mesh_update* mesh_updates,
    size_t update_count)
{
    return henka_scene_apply_entity_local_presentation_batch_internal(
        scene, entities, updates, mesh_updates, NULL, update_count);
}

henka_result henka_scene_apply_entity_local_mesh_refresh_with_material_assets_batch(
    henka_scene* scene,
    const henka_entity* entities,
    const henka_scene_entity_presentation_update* updates,
    const henka_scene_entity_mesh_update* mesh_updates,
    const henka_scene_entity_material_asset_update* material_asset_updates,
    size_t update_count)
{
    return henka_scene_apply_entity_local_presentation_batch_internal(
        scene,
        entities,
        updates,
        mesh_updates,
        material_asset_updates,
        update_count);
}

static bool henka_scene_prepare_entity_transform_update(
    const henka_scene_entity_transform_update* update,
    henka_transform* out_sanitized_transform,
    henka_transform* out_local_transform)
{
    henka_scene_entity_record* record;
    const henka_scene_entity_record* parent_record;
    henka_bounds world_bounds;

    if (update == NULL ||
        out_sanitized_transform == NULL ||
        out_local_transform == NULL ||
        (record = henka_scene_get_entity_record(update->scene, update->entity)) == NULL ||
        (record->flags & HENKA_SCENE_ENTITY_FLAG_HELPER) != 0U ||
        !henka_transform_is_valid(update->transform))
    {
        return false;
    }

    *out_sanitized_transform = henka_transform_sanitize(update->transform);
    if (record->has_local_bounds &&
        !henka_scene_try_transform_bounds(
            record->local_bounds,
            *out_sanitized_transform,
            &world_bounds))
    {
        return false;
    }

    parent_record = henka_scene_get_entity_record_const(update->scene, record->parent);
    if (record->parent == HENKA_INVALID_ENTITY)
    {
        *out_local_transform = *out_sanitized_transform;
    }
    else if (parent_record == NULL ||
        !henka_scene_try_world_to_local_transform(
            parent_record->transform,
            *out_sanitized_transform,
            out_local_transform))
    {
        return false;
    }

    return henka_scene_validate_hierarchy_subtree(
        update->scene, update->entity, *out_sanitized_transform) == HENKA_SUCCESS;
}

henka_result henka_scene_apply_entity_transform_updates(
    const henka_scene_entity_transform_update* updates,
    size_t update_count)
{
    size_t index;

    if (update_count == 0U)
    {
        return HENKA_SUCCESS;
    }
    if (updates == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    /* Validate all inputs and reject ambiguous duplicate links before any
     * scene is changed. This keeps a multi-body physics commit deterministic
     * and makes its commit phase allocation-free. */
    for (index = 0U; index < update_count; ++index)
    {
        henka_transform sanitized_transform;
        henka_transform local_transform;
        size_t previous_index;

        if (!henka_scene_prepare_entity_transform_update(
                &updates[index],
                &sanitized_transform,
                &local_transform))
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        for (previous_index = 0U; previous_index < index; ++previous_index)
        {
            if (updates[previous_index].scene == updates[index].scene &&
                updates[previous_index].entity == updates[index].entity)
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
        }
    }

    /* Capacity is counted per scene because one physics world may link
     * bodies to more than one scene. */
    for (index = 0U; index < update_count; ++index)
    {
        size_t previous_index;
        bool first_scene = true;
        uint64_t mutation_count = 0U;

        for (previous_index = 0U; previous_index < index; ++previous_index)
        {
            if (updates[previous_index].scene == updates[index].scene)
            {
                first_scene = false;
                break;
            }
        }
        if (!first_scene)
        {
            continue;
        }

        for (previous_index = index; previous_index < update_count; ++previous_index)
        {
            henka_transform sanitized_transform;
            henka_transform local_transform;
            henka_scene_entity_record* record;

            if (updates[previous_index].scene != updates[index].scene ||
                !henka_scene_prepare_entity_transform_update(
                    &updates[previous_index],
                    &sanitized_transform,
                    &local_transform))
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
            record = henka_scene_get_entity_record(
                updates[previous_index].scene,
                updates[previous_index].entity);
            if (!henka_scene_presentation_transform_equal(
                    record->transform,
                    sanitized_transform))
            {
                if (mutation_count == UINT64_MAX)
                {
                    return HENKA_ERROR_LIMIT;
                }
                ++mutation_count;
            }
        }
        if (mutation_count != 0U &&
            !henka_scene_has_render_revision_capacity(
                updates[index].scene,
                mutation_count))
        {
            return HENKA_ERROR_LIMIT;
        }
    }

    /* No operation below this point allocates or can fail. */
    for (index = 0U; index < update_count; ++index)
    {
        henka_transform sanitized_transform;
        henka_transform local_transform;
        henka_scene_entity_record* record;

        (void)henka_scene_prepare_entity_transform_update(
            &updates[index],
            &sanitized_transform,
            &local_transform);
        record = henka_scene_get_entity_record(
            updates[index].scene,
            updates[index].entity);
        if (!henka_scene_presentation_transform_equal(
                record->transform,
                sanitized_transform))
        {
            record->local_transform = local_transform;
            henka_scene_apply_hierarchy_subtree(
                updates[index].scene,
                updates[index].entity,
                sanitized_transform);
            (void)henka_scene_bump_render_revision(updates[index].scene);
        }
    }

    return HENKA_SUCCESS;
}

static henka_result henka_scene_grow(henka_scene* scene)
{
    size_t allocation_size;
    size_t index;
    size_t new_capacity;
    henka_scene_entity_record* new_entities;
    uint32_t* new_active_slots;
    size_t slot_bytes;
    size_t required;

    if (scene == NULL ||
        !henka_checked_size_add(scene->entity_capacity, 1U, &required) ||
        !henka_checked_array_capacity(
            scene->entity_capacity,
            required,
            8U,
            sizeof(*new_entities),
            HENKA_SCENE_ENTITY_SLOT_CAPACITY,
            &new_capacity) ||
        !henka_checked_size_multiply(new_capacity, sizeof(*new_entities), &allocation_size) ||
        !henka_checked_size_multiply(new_capacity, sizeof(*new_active_slots), &slot_bytes))
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    /* Reserve the index first. A failed record realloc leaves both old
     * allocations and all logical state intact. */
    new_active_slots = henka_malloc(slot_bytes);
    if (new_active_slots == NULL) return HENKA_ERROR_OUT_OF_MEMORY;
    if (scene->entity_count != 0U)
        memcpy(new_active_slots, scene->active_slots,
            scene->entity_count * sizeof(*new_active_slots));
    new_entities = henka_realloc(scene->entities, allocation_size);
    if (new_entities == NULL)
    {
        henka_free(new_active_slots);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    for (index = scene->entity_capacity; index < new_capacity; ++index)
    {
        /* realloc does not initialize newly allocated entity slots. Start
         * from a fully defined value before applying nonzero defaults. */
        new_entities[index] = (henka_scene_entity_record){0};
        new_entities[index].active = false;
        new_entities[index].generation = 1U;
        new_entities[index].visible = true;
        new_entities[index].flags = HENKA_SCENE_ENTITY_FLAG_NONE;
        new_entities[index].parent = HENKA_INVALID_ENTITY;
        new_entities[index].name = NULL;
        new_entities[index].tag = NULL;
        new_entities[index].local_transform = henka_transform_identity();
        new_entities[index].transform = henka_transform_identity();
        new_entities[index].previous_transform = henka_transform_identity();
        new_entities[index].previous_transform_valid = false;
        new_entities[index].mesh = NULL;
        new_entities[index].material = henka_material_default();
        new_entities[index].material_asset = NULL;
        new_entities[index].material_asset_revision = 0U;
        new_entities[index].material_asset_overridden = false;
        new_entities[index].material_name = NULL;
        new_entities[index].has_local_bounds = false;
        new_entities[index].local_bounds = (henka_bounds){{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}};
        new_entities[index].interaction = (henka_interaction_desc){false, 2.0f, NULL};
        new_entities[index].interaction_proxy_parent=HENKA_INVALID_ENTITY;
        new_entities[index].interaction_prompt = NULL;
    }

    henka_free(scene->active_slots);
    scene->active_slots = new_active_slots;
    scene->entities = new_entities;
    scene->entity_capacity = new_capacity;
    return HENKA_SUCCESS;
}

henka_result henka_scene_create(henka_scene** out_scene)
{
    henka_scene* scene;
    henka_scene_render_settings render_settings;

    if (out_scene == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    *out_scene = NULL;

    scene = henka_calloc(1U, sizeof(*scene));
    if (scene == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    render_settings = henka_scene_render_settings_default();
    scene->light_direction = render_settings.light_direction;
    scene->light_color = render_settings.light_color;
    scene->light_intensity = render_settings.light_intensity;
    scene->ambient_color = render_settings.ambient_color;
    scene->environment = henka_scene_environment_default();
    scene->fog = render_settings.fog;
    scene->render_revision = 1U;
    scene->content_revision = 1U;

    *out_scene = scene;
    return HENKA_SUCCESS;
}

henka_result henka_scene_clone(
    const henka_scene* source,
    henka_scene** out_clone)
{
    henka_scene* clone;
    size_t allocation_size;
    size_t index;
    henka_result result;

    if (out_clone == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_clone = NULL;
    if (source == NULL || source->destroyed || source->entity_count > HENKA_SCENE_ENTITY_SLOT_CAPACITY ||
        source->entity_count > source->entity_capacity ||
        source->entity_capacity > henka_checked_array_maximum(sizeof(*source->entities), HENKA_SCENE_ENTITY_SLOT_CAPACITY) ||
        !henka_checked_size_multiply(
            source->entity_capacity,
            sizeof(*source->entities),
            &allocation_size))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    result = henka_scene_create(&clone);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    clone->camera = source->camera;
    clone->has_camera = source->has_camera;
    clone->light_direction = source->light_direction;
    clone->light_color = source->light_color;
    clone->light_intensity = source->light_intensity;
    clone->ambient_color = source->ambient_color;
    clone->environment = source->environment;
    clone->precipitation = source->precipitation;
    clone->day_carry = source->day_carry;
    memcpy(clone->cloud_carry, source->cloud_carry, sizeof(clone->cloud_carry));
    clone->precipitation_carry = source->precipitation_carry;
    memcpy(clone->reflection_probes, source->reflection_probes, sizeof(clone->reflection_probes));
    memcpy(clone->reflection_probe_active, source->reflection_probe_active, sizeof(clone->reflection_probe_active));
    clone->render_revision = source->render_revision;
    clone->content_revision = source->content_revision;
    memcpy(clone->local_lights, source->local_lights, sizeof(clone->local_lights));
    memcpy(clone->local_light_active, source->local_light_active, sizeof(clone->local_light_active));
    result=henka_local_light_copy(&clone->extended_lights,&source->extended_lights);
    if(result!=HENKA_SUCCESS){henka_scene_destroy(clone);return result;}
    clone->fog = source->fog;

    if (source->entity_capacity == 0U)
    {
        *out_clone = clone;
        return HENKA_SUCCESS;
    }

    clone->entities = henka_malloc(allocation_size);
    if (clone->entities == NULL)
    {
        henka_scene_destroy(clone);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    memset(clone->entities, 0, allocation_size);
    clone->entity_capacity = source->entity_capacity;
    clone->active_slots = henka_malloc(source->entity_capacity * sizeof(*clone->active_slots));
    if (clone->active_slots == NULL)
    {
        henka_scene_destroy(clone);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    if (source->entity_count != 0U)
        memcpy(clone->active_slots, source->active_slots,
            source->entity_count * sizeof(*clone->active_slots));
    clone->entity_count = source->entity_count;
    clone->roots = source->roots;

    for (index = 0U; index < source->entity_capacity; ++index)
    {
        clone->entities[index] = source->entities[index];
        clone->entities[index].name = NULL;
        clone->entities[index].tag = NULL;
        clone->entities[index].material_name = NULL;
        clone->entities[index].interaction_prompt = NULL;

        result = henka_scene_duplicate_text(source->entities[index].name, &clone->entities[index].name);
        if (result == HENKA_SUCCESS)
        {
            result = henka_scene_duplicate_text(source->entities[index].tag, &clone->entities[index].tag);
        }
        if (result == HENKA_SUCCESS)
        {
            result = henka_scene_duplicate_text(
                source->entities[index].material_name,
                &clone->entities[index].material_name);
        }
        if (result == HENKA_SUCCESS)
        {
            result = henka_scene_duplicate_text(
                source->entities[index].interaction_prompt,
                &clone->entities[index].interaction_prompt);
        }
        if (result != HENKA_SUCCESS)
        {
            henka_scene_destroy(clone);
            return result;
        }

        clone->entities[index].material.name = clone->entities[index].material_name != NULL
            ? clone->entities[index].material_name
            : source->entities[index].material.name;
        clone->entities[index].interaction.prompt = clone->entities[index].interaction_prompt;
    }

    *out_clone = clone;
    return HENKA_SUCCESS;
}

henka_result henka_scene_replace_contents(
    henka_scene* destination,
    henka_scene* prepared_source)
{
    henka_scene temporary;
    size_t index;
    size_t destination_physics_links;
    const void* destination_physics2d_owner;
    size_t destination_audio_links;

    if (destination == NULL || prepared_source == NULL ||
        destination == prepared_source || destination->destroyed ||
        prepared_source->destroyed ||
        prepared_source->linked_physics_ref_count != 0U ||
        prepared_source->linked_physics2d_owner != NULL ||
        prepared_source->linked_audio_ref_count != 0U ||
        destination->entity_capacity != prepared_source->entity_capacity ||
        destination->entity_count != prepared_source->entity_count)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (index = 0U; index < destination->entity_capacity; ++index)
    {
        if (destination->entities[index].active !=
                prepared_source->entities[index].active ||
            destination->entities[index].generation !=
                prepared_source->entities[index].generation)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }

    destination_physics_links = destination->linked_physics_ref_count;
    destination_physics2d_owner = destination->linked_physics2d_owner;
    destination_audio_links = destination->linked_audio_ref_count;
    temporary = *destination;
    *destination = *prepared_source;
    *prepared_source = temporary;
    destination->linked_physics_ref_count = destination_physics_links;
    destination->linked_physics2d_owner = destination_physics2d_owner;
    destination->linked_audio_ref_count = destination_audio_links;
    prepared_source->linked_physics_ref_count = 0U;
    prepared_source->linked_physics2d_owner = NULL;
    prepared_source->linked_audio_ref_count = 0U;
    return HENKA_SUCCESS;
}

henka_result henka_scene_replace_contents_structural(
    henka_scene* destination,
    henka_scene* prepared_source)
{
    henka_scene temporary;
    size_t destination_active_count;
    size_t prepared_active_count;
    size_t destination_physics_links;
    const void* destination_physics2d_owner;
    size_t destination_audio_links;
    size_t index;
    bool removes_existing_identity;

    if (destination == NULL || prepared_source == NULL ||
        destination == prepared_source || destination->destroyed ||
        prepared_source->destroyed ||
        prepared_source->linked_physics_ref_count != 0U ||
        prepared_source->linked_physics2d_owner != NULL ||
        prepared_source->linked_audio_ref_count != 0U ||
        destination->entity_capacity > henka_checked_array_maximum(sizeof(*destination->entities), HENKA_SCENE_ENTITY_SLOT_CAPACITY) ||
        prepared_source->entity_capacity > henka_checked_array_maximum(sizeof(*prepared_source->entities), HENKA_SCENE_ENTITY_SLOT_CAPACITY) ||
        destination->entity_count > destination->entity_capacity ||
        prepared_source->entity_count > prepared_source->entity_capacity)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    destination_active_count = 0U;
    for (index = 0U; index < destination->entity_capacity; ++index)
    {
        if (destination->entities[index].active)
        {
            destination_active_count += 1U;
        }
    }
    if (destination_active_count != destination->entity_count)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    prepared_active_count = 0U;
    for (index = 0U; index < prepared_source->entity_capacity; ++index)
    {
        if (prepared_source->entities[index].active)
        {
            prepared_active_count += 1U;
        }
    }
    if (prepared_active_count != prepared_source->entity_count)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    removes_existing_identity = false;
    for (index = 0U; index < destination->entity_capacity; ++index)
    {
        const henka_scene_entity_record* destination_record =
            &destination->entities[index];

        if (!destination_record->active)
        {
            continue;
        }

        if (index >= prepared_source->entity_capacity ||
            !prepared_source->entities[index].active ||
            prepared_source->entities[index].generation !=
                destination_record->generation)
        {
            removes_existing_identity = true;
            break;
        }
    }

    destination_physics_links = destination->linked_physics_ref_count;
    destination_physics2d_owner = destination->linked_physics2d_owner;
    destination_audio_links = destination->linked_audio_ref_count;

    if (removes_existing_identity &&
        (destination_physics_links != 0U || destination_physics2d_owner != NULL ||
            destination_audio_links != 0U))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    temporary = *destination;
    *destination = *prepared_source;
    *prepared_source = temporary;

    destination->linked_physics_ref_count = destination_physics_links;
    destination->linked_physics2d_owner = destination_physics2d_owner;
    destination->linked_audio_ref_count = destination_audio_links;
    prepared_source->linked_physics_ref_count = 0U;
    prepared_source->linked_physics2d_owner = NULL;
    prepared_source->linked_audio_ref_count = 0U;

    return HENKA_SUCCESS;
}
void henka_scene_destroy(henka_scene* scene)
{
    size_t index;

    if (scene == NULL || scene->destroyed)
    {
        return;
    }

    scene->destroyed = true;

    for (index = 0U; index < scene->entity_capacity; ++index)
    {
        henka_free(scene->entities[index].name);
        henka_free(scene->entities[index].tag);
        henka_free(scene->entities[index].material_name);
        henka_free(scene->entities[index].interaction_prompt);
    }

    henka_free(scene->entities);
    henka_free(scene->active_slots);
    henka_free(scene->hierarchy_frames);
    henka_free(scene->extended_lights.entries);
    scene->extended_lights=(henka_local_light_extension){0};
    scene->entities = NULL;
    scene->active_slots = NULL;
    scene->hierarchy_frames = NULL;
    scene->hierarchy_frame_capacity = 0U;
    scene->entity_capacity = 0U;
    scene->entity_count = 0U;
    scene->roots = (henka_scene_children){0};
    henka_scene_release_if_destroyed(scene);
}

uint64_t henka_scene_get_render_revision(const henka_scene* scene)
{
    return scene == NULL || scene->destroyed ? 0U : scene->render_revision;
}

bool henka_scene_has_render_revision_capacity(
    const henka_scene* scene,
    uint64_t mutation_count)
{
    if (scene == NULL || scene->destroyed || mutation_count == 0U)
    {
        return false;
    }
    return mutation_count <= UINT64_MAX - scene->render_revision &&
        mutation_count <= UINT64_MAX - scene->content_revision;
}

henka_entity henka_scene_create_entity(henka_scene* scene)
{
    return henka_scene_create_entity_named(scene, NULL);
}

/* The sorted index has slot[i] >= i. Before the first free slot,
 * slot[i] == i; after it, slot[i] > i. Binary search finds that gap
 * without walking all occupied entities. */
static size_t henka_scene_first_free_slot(const henka_scene* scene)
{
    size_t first = 0U;
    size_t end = scene->entity_count;
    while (first < end)
    {
        const size_t middle = first + (end - first) / 2U;
        if ((size_t)scene->active_slots[middle] == middle) first = middle + 1U;
        else end = middle;
    }
    return first;
}

static size_t henka_scene_active_slot_lower_bound(const henka_scene* scene, uint32_t slot)
{
    size_t first = 0U;
    size_t end = scene->entity_count;
    while (first < end)
    {
        const size_t middle = first + (end - first) / 2U;
        if (scene->active_slots[middle] < slot) first = middle + 1U;
        else end = middle;
    }
    return first;
}

henka_entity henka_scene_create_entity_named(henka_scene* scene, const char* name)
{
    size_t index;
    uint64_t generation;
    henka_entity entity;
    henka_scene_entity_record* record;
    char* copy = NULL;

    if (scene == NULL ||
        scene->entity_count >= HENKA_SCENE_ENTITY_SLOT_CAPACITY ||
        !henka_scene_render_revision_available(scene))
        return HENKA_INVALID_ENTITY;

    index = henka_scene_first_free_slot(scene);
    if (henka_scene_duplicate_text(name, &copy) != HENKA_SUCCESS)
        return HENKA_INVALID_ENTITY;
    if (index == scene->entity_capacity && henka_scene_grow(scene) != HENKA_SUCCESS)
    {
        henka_free(copy);
        return HENKA_INVALID_ENTITY;
    }
    record = &scene->entities[index];
    generation = record->generation;
    entity = henka_scene_make_entity(index, generation);
    if (record->active || entity == HENKA_INVALID_ENTITY)
    {
        henka_free(copy);
        return HENKA_INVALID_ENTITY;
    }
    henka_free(record->name);
    henka_free(record->tag);
    henka_free(record->material_name);
    henka_free(record->interaction_prompt);
    *record = (henka_scene_entity_record){0};
    record->generation = generation;
    record->active = true;
    record->visible = true;
    record->renderer_enabled = true;
    record->transform = henka_transform_identity();
    record->local_transform = henka_transform_identity();
    record->previous_transform = henka_transform_identity();
    record->material = henka_material_default();
    record->local_bounds = (henka_bounds){{0.0f, 0.0f, 0.0f}, {0.5f, 0.5f, 0.5f}};
    record->interaction = (henka_interaction_desc){false, 2.0f, NULL};
    record->interaction_proxy_parent=HENKA_INVALID_ENTITY;
    record->selection_owner = entity;
    record->name = copy;

    henka_scene_link_child(scene, entity, record, HENKA_INVALID_ENTITY);
    if (index < scene->entity_count)
        memmove(&scene->active_slots[index + 1U], &scene->active_slots[index],
            (scene->entity_count - index) * sizeof(*scene->active_slots));
    scene->active_slots[index] = (uint32_t)index;
    ++scene->entity_count;
    henka_scene_bump_render_revision(scene);
    record->selection_revision = scene->content_revision;
    return entity;
}

void henka_scene_destroy_entity(henka_scene* scene, henka_entity entity)
{
    henka_scene_entity_record* record;
    size_t index;
    size_t ordinal;
    uint32_t slot;

    record = henka_scene_get_entity_record(scene, entity);
    if (record == NULL)
    {
        return;
    }
    if (!henka_scene_render_revision_available(scene))
    {
        return;
    }

    slot = (uint32_t)(record - scene->entities);
    ordinal = henka_scene_active_slot_lower_bound(scene, slot);
    if (ordinal >= scene->entity_count || scene->active_slots[ordinal] != slot)
        return;

    /* A logical owner is a presentation relationship, not an ownership
     * lifetime. Promote its children to independent roots before retiring the
     * owner so stale selection handles cannot survive a destroy/reuse cycle. */
    for (index = 0U; index < scene->entity_count; ++index)
    {
        const size_t child_slot = scene->active_slots[index];
        henka_scene_entity_record* child = &scene->entities[child_slot];
        if (child->selection_owner == entity)
            child->selection_owner = henka_scene_make_entity(child_slot, child->generation);
    }

    henka_scene_unlink_child(scene, record);
    while (record->children.first != HENKA_INVALID_ENTITY)
    {
        const henka_entity child_entity = record->children.first;
        henka_scene_entity_record* child = henka_scene_get_entity_record(scene, child_entity);
        henka_scene_unlink_child(scene, child);
        child->local_transform = child->transform;
        henka_scene_link_child(scene, child_entity, child, HENKA_INVALID_ENTITY);
    }
    record->parent = HENKA_INVALID_ENTITY;
    record->active = false;
    record->has_sprite2d = false;
    record->sprite2d = (henka_scene_sprite2d){0};
    henka_scene_advance_entity_generation(record);
    record->visible = true;
    record->renderer_enabled = true;
    record->flags = HENKA_SCENE_ENTITY_FLAG_NONE;
    record->selection_owner = HENKA_INVALID_ENTITY;
    record->mesh = NULL;
    record->material = henka_material_default();
    record->material_asset = NULL;
    record->material_asset_revision = 0U;
    record->material_asset_overridden = false;
    henka_free(record->name);
    henka_free(record->tag);
    henka_free(record->material_name);
    henka_free(record->interaction_prompt);
    record->name = NULL;
    record->tag = NULL;
    record->material_name = NULL;
    record->interaction_prompt = NULL;
    record->has_local_bounds = false;
    record->interaction = (henka_interaction_desc){false, 2.0f, NULL};
    record->interaction_proxy_parent=HENKA_INVALID_ENTITY;
    --scene->entity_count;
    if (ordinal < scene->entity_count)
        memmove(&scene->active_slots[ordinal], &scene->active_slots[ordinal + 1U],
            (scene->entity_count - ordinal) * sizeof(*scene->active_slots));
    henka_scene_bump_render_revision(scene);
}

bool henka_scene_is_entity_valid(const henka_scene* scene, henka_entity entity)
{
    return henka_scene_get_entity_record_const(scene, entity) != NULL;
}

bool henka_scene_is_entity_visible(const henka_scene* scene, henka_entity entity)
{
    const henka_scene_entity_record* record;

    record = henka_scene_get_entity_record_const(scene, entity);
    return record != NULL ? record->visible : false;
}

uint64_t henka_scene_get_entity_selection_revision(const henka_scene* scene, henka_entity entity)
{
    const henka_scene_entity_record* record = henka_scene_get_entity_record_const(scene, entity);
    return record != NULL ? record->selection_revision : 0U;
}

bool henka_scene_is_entity_renderer_enabled(
    const henka_scene* scene,
    henka_entity entity)
{
    const henka_scene_entity_record* record;

    record = henka_scene_get_entity_record_const(scene, entity);
    return record != NULL ? record->renderer_enabled : false;
}

size_t henka_scene_get_entity_count(const henka_scene* scene)
{
    if (scene == NULL || scene->destroyed)
    {
        return 0U;
    }

    return scene->entity_count;
}

henka_entity henka_scene_get_entity_at_storage_index(
    const henka_scene* scene,
    size_t index)
{
    if (scene == NULL || index >= scene->entity_capacity ||
        !scene->entities[index].active)
    {
        return HENKA_INVALID_ENTITY;
    }
    return henka_scene_make_entity(index, scene->entities[index].generation);
}

henka_entity henka_scene_get_entity_at_index(const henka_scene* scene, size_t index)
{
    size_t slot;
    if (scene == NULL || scene->destroyed || index >= scene->entity_count)
        return HENKA_INVALID_ENTITY;
    slot = scene->active_slots[index];
    return henka_scene_make_entity(slot, scene->entities[slot].generation);
}

const char* henka_scene_get_entity_name(const henka_scene* scene, henka_entity entity)
{
    const henka_scene_entity_record* record;

    record = henka_scene_get_entity_record_const(scene, entity);
    if (record == NULL)
    {
        return NULL;
    }

    return record->name;
}

const char* henka_scene_get_entity_tag(const henka_scene* scene, henka_entity entity)
{
    const henka_scene_entity_record* record;

    record = henka_scene_get_entity_record_const(scene, entity);
    if (record == NULL)
    {
        return NULL;
    }

    return record->tag;
}

henka_result henka_scene_find_entity_by_name(const henka_scene* scene, const char* name, henka_entity* out_entity)
{
    size_t index;

    if (scene == NULL || name == NULL || name[0] == '\0' || out_entity == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    *out_entity = HENKA_INVALID_ENTITY;

    for (index = 0U; index < scene->entity_capacity; ++index)
    {
        if (!scene->entities[index].active || scene->entities[index].name == NULL)
        {
            continue;
        }

        if (strcmp(scene->entities[index].name, name) == 0)
        {
            *out_entity = henka_scene_make_entity(
                index,
                scene->entities[index].generation);
            return HENKA_SUCCESS;
        }
    }

    return HENKA_ERROR_UNKNOWN;
}

henka_result henka_scene_find_entity_by_tag(const henka_scene* scene, const char* tag, henka_entity* out_entity)
{
    size_t index;

    if (scene == NULL || tag == NULL || tag[0] == '\0' || out_entity == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    *out_entity = HENKA_INVALID_ENTITY;
    for (index = 0U; index < scene->entity_capacity; ++index)
    {
        if (!scene->entities[index].active || scene->entities[index].tag == NULL)
        {
            continue;
        }

        if (strcmp(scene->entities[index].tag, tag) == 0)
        {
            *out_entity = henka_scene_make_entity(
                index,
                scene->entities[index].generation);
            return HENKA_SUCCESS;
        }
    }

    return HENKA_ERROR_UNKNOWN;
}

henka_result henka_scene_get_entity_info(const henka_scene* scene, henka_entity entity, henka_scene_object_info* out_info)
{
    const henka_scene_entity_record* record;

    if (out_info == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    record = henka_scene_get_entity_record_const(scene, entity);
    if (record == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    out_info->entity = entity;
    out_info->name = record->name;
    out_info->tag = record->tag;
    out_info->visible = record->visible;
    out_info->renderer_enabled = record->renderer_enabled;
    out_info->has_bounds = record->has_local_bounds;
    out_info->local_bounds = record->local_bounds;
    out_info->transform = record->transform;
    return HENKA_SUCCESS;
}

henka_result henka_scene_get_entity_transform(const henka_scene* scene, henka_entity entity, henka_transform* out_transform)
{
    const henka_scene_entity_record* record;

    record = henka_scene_get_entity_record_const(scene, entity);
    if (record == NULL || out_transform == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    *out_transform = record->transform;
    return HENKA_SUCCESS;
}

henka_result henka_scene_get_entity_local_transform(
    const henka_scene* scene,
    henka_entity entity,
    henka_transform* out_transform)
{
    const henka_scene_entity_record* record;

    if (out_transform == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_transform = henka_transform_identity();
    record = henka_scene_get_entity_record_const(scene, entity);
    if (record == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_transform = record->local_transform;
    return HENKA_SUCCESS;
}

henka_result henka_scene_get_entity_world_transform(
    const henka_scene* scene,
    henka_entity entity,
    henka_transform* out_transform)
{
    return henka_scene_get_entity_transform(scene, entity, out_transform);
}

henka_result henka_scene_get_entity_parent(
    const henka_scene* scene,
    henka_entity entity,
    henka_entity* out_parent)
{
    const henka_scene_entity_record* record;

    if (out_parent == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_parent = HENKA_INVALID_ENTITY;
    record = henka_scene_get_entity_record_const(scene, entity);
    if (record == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_parent = record->parent;
    return HENKA_SUCCESS;
}

henka_result henka_scene_get_entity_child_count(
    const henka_scene* scene,
    henka_entity parent,
    size_t* out_count)
{
    const henka_scene_children* list;
    if (out_count == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_count = 0U;
    list = henka_scene_child_list_const(scene, parent);
    if (list == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_count = list->count;
    return HENKA_SUCCESS;
}

henka_result henka_scene_get_entity_child_at_index(
    const henka_scene* scene,
    henka_entity parent,
    size_t index,
    henka_entity* out_child)
{
    const henka_scene_children* list;
    henka_entity cursor;
    bool forward;
    size_t steps;
    if (out_child == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_child = HENKA_INVALID_ENTITY;
    list = henka_scene_child_list_const(scene, parent);
    if (list == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    if (index >= list->count) return HENKA_ERROR_UNKNOWN;
    forward = index <= list->count - 1U - index;
    steps = forward ? index : list->count - 1U - index;
    cursor = forward ? list->first : list->last;
    while (steps != 0U)
    {
        const henka_scene_entity_record* record = henka_scene_get_entity_record_const(scene, cursor);
        if (record == NULL) return HENKA_ERROR_INVALID_STATE;
        cursor = forward ? record->next_sibling : record->previous_sibling;
        --steps;
    }
    if (henka_scene_get_entity_record_const(scene, cursor) == NULL) return HENKA_ERROR_INVALID_STATE;
    *out_child = cursor;
    return HENKA_SUCCESS;
}

henka_result henka_scene_get_entity_next_sibling(
    const henka_scene* scene,
    henka_entity entity,
    henka_entity* out_next)
{
    const henka_scene_entity_record* record;
    const henka_scene_entity_record* next;
    if (out_next == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_next = HENKA_INVALID_ENTITY;
    record = henka_scene_get_entity_record_const(scene, entity);
    if (record == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    if (record->next_sibling == HENKA_INVALID_ENTITY) return HENKA_SUCCESS;
    next = henka_scene_get_entity_record_const(scene, record->next_sibling);
    if (next == NULL || next->parent != record->parent ||
        next->previous_sibling != entity)
    {
        return HENKA_ERROR_INVALID_STATE;
    }
    *out_next = record->next_sibling;
    return HENKA_SUCCESS;
}

henka_result henka_scene_get_entity_mesh(const henka_scene* scene, henka_entity entity, henka_mesh** out_mesh)
{
    const henka_scene_entity_record* record;

    if (out_mesh == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    record = henka_scene_get_entity_record_const(scene, entity);
    if (record == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    *out_mesh = record->mesh;
    return HENKA_SUCCESS;
}

henka_result henka_scene_get_entity_material(const henka_scene* scene, henka_entity entity, henka_material* out_material)
{
    const henka_scene_entity_record* record;

    if (out_material == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    record = henka_scene_get_entity_record_const(scene, entity);
    if (record == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    *out_material = record->material;
    return HENKA_SUCCESS;
}

henka_result henka_scene_get_entity_material_asset(
    const henka_scene* scene,
    henka_entity entity,
    const henka_material_asset** out_asset)
{
    const henka_scene_entity_record* record;

    if (out_asset == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    record = henka_scene_get_entity_record_const(scene, entity);
    if (record == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    *out_asset = record->material_asset;
    return HENKA_SUCCESS;
}

henka_result henka_scene_get_entity_local_bounds(const henka_scene* scene, henka_entity entity, henka_bounds* out_bounds)
{
    const henka_scene_entity_record* record;

    if (out_bounds == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    record = henka_scene_get_entity_record_const(scene, entity);
    if (record == NULL || !record->has_local_bounds)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    *out_bounds = record->local_bounds;
    return HENKA_SUCCESS;
}

henka_result henka_scene_get_entity_world_bounds(const henka_scene* scene, henka_entity entity, henka_bounds* out_bounds)
{
    const henka_scene_entity_record* record;

    if (out_bounds == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    *out_bounds = (henka_bounds){{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}};
    record = henka_scene_get_entity_record_const(scene, entity);
    if (record == NULL || !record->has_local_bounds ||
        !henka_scene_try_transform_bounds(record->local_bounds, record->transform, out_bounds))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    return HENKA_SUCCESS;
}

henka_result henka_scene_get_entity_interaction(const henka_scene* scene, henka_entity entity, henka_interaction_desc* out_interaction)
{
    const henka_scene_entity_record* record;

    if (out_interaction == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    record = henka_scene_get_entity_record_const(scene, entity);
    if (record == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    *out_interaction = record->interaction;
    return HENKA_SUCCESS;
}

henka_result henka_scene_get_entity_interaction_proxy_parent(const henka_scene* scene,
    henka_entity entity,henka_entity* out_parent)
{
    const henka_scene_entity_record* record=henka_scene_get_entity_record_const(scene,entity);
    if(!record || !out_parent) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_parent=record->interaction_proxy_parent;
    return HENKA_SUCCESS;
}

henka_result henka_scene_get_entity_flags(const henka_scene* scene, henka_entity entity, uint32_t* out_flags)
{
    const henka_scene_entity_record* record;

    if (out_flags == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    record = henka_scene_get_entity_record_const(scene, entity);
    if (record == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    *out_flags = record->flags;
    return HENKA_SUCCESS;
}

henka_result henka_scene_get_entity_selection_owner(
    const henka_scene* scene,
    henka_entity entity,
    henka_entity* out_owner)
{
    const henka_scene_entity_record* record;
    const henka_scene_entity_record* owner_record;

    if (out_owner == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_owner = HENKA_INVALID_ENTITY;
    record = henka_scene_get_entity_record_const(scene, entity);
    if (record == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    owner_record = henka_scene_get_entity_record_const(scene, record->selection_owner);
    if (owner_record == NULL || (owner_record->flags & HENKA_SCENE_ENTITY_FLAG_HELPER) != 0U)
    {
        return HENKA_ERROR_UNKNOWN;
    }
    *out_owner = record->selection_owner;
    return HENKA_SUCCESS;
}

henka_result henka_scene_set_entity_selection_owner(
    henka_scene* scene,
    henka_entity entity,
    henka_entity owner)
{
    henka_scene_entity_record* record;
    const henka_scene_entity_record* owner_record;

    record = henka_scene_get_entity_record(scene, entity);
    owner_record = henka_scene_get_entity_record_const(scene, owner);
    if (record == NULL || owner_record == NULL ||
        (record->flags & HENKA_SCENE_ENTITY_FLAG_HELPER) != 0U ||
        (owner != entity &&
            (owner_record->selection_owner != owner ||
                (owner_record->flags & HENKA_SCENE_ENTITY_FLAG_HELPER) != 0U)))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!henka_scene_render_revision_available(scene))
    {
        return HENKA_ERROR_LIMIT;
    }

    /* owner == entity is the canonical reset-to-self operation.
     * A non-self owner must already be a valid logical selection root.
     * Without this self-reset exception, assigning an entity to another
     * owner is irreversible through the public scene authority. */
    record->selection_owner = owner;
    henka_scene_bump_render_revision(scene);
    return HENKA_SUCCESS;
}


static henka_sprite2d_item henka_scene_sprite2d_item(const henka_scene_entity_record* record,
    henka_entity entity, const henka_scene_sprite2d* sprite)
{
    henka_sprite2d_item item = {0};
    item.world = record->transform;
    item.region = sprite->region;
    item.tint = sprite->tint;
    item.entity_id = entity;
    item.texture_key = sprite->texture_key;
    item.material_key = sprite->material_key;
    item.layer = sprite->layer;
    item.order = sprite->order;
    item.visible = record->visible && record->renderer_enabled;
    return item;
}

static bool henka_scene_sprite2d_equal(const henka_scene_sprite2d* a,
    const henka_scene_sprite2d* b)
{
    const henka_sprite2d_region* x = &a->region;
    const henka_sprite2d_region* y = &b->region;
    return a->texture_key == b->texture_key && a->material_key == b->material_key &&
        a->layer == b->layer && a->order == b->order &&
        a->tint.x == b->tint.x && a->tint.y == b->tint.y &&
        a->tint.z == b->tint.z && a->tint.w == b->tint.w &&
        x->texture_width == y->texture_width && x->texture_height == y->texture_height &&
        x->x == y->x && x->y == y->y && x->width == y->width && x->height == y->height &&
        x->pixels_per_unit == y->pixels_per_unit && x->pivot.x == y->pivot.x &&
        x->pivot.y == y->pivot.y && x->flip_x == y->flip_x && x->flip_y == y->flip_y &&
        x->texture_vertically_flipped == y->texture_vertically_flipped;
}

henka_result henka_scene_apply_2d_frame_with_poses(henka_scene* scene,henka_entity player,
    const henka_transform* transform,const henka_scene_sprite2d* sprite,const henka_camera* camera,
    const henka_scene_frame2d_sprite_update* updates,size_t count,
    const henka_scene_frame2d_pose_update* poses,size_t pose_count)
{
    if (!scene || scene->destroyed || count>HENKA_SCENE_FRAME2D_MAX_SPRITES || (count && !updates) ||
        pose_count>HENKA_SCENE_FRAME2D_MAX_POSES || (pose_count && !poses) ||
        (player!=HENKA_INVALID_ENTITY && (!transform || !sprite)) ||
        (player==HENKA_INVALID_ENTITY && (transform || sprite)) ||
        (camera && !henka_camera_is_valid(camera))) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_scene_entity_record* record=NULL;
    henka_transform next={0};
    bool pose_changed=false,sprite_changed=false,other_changed=false;
    if (player!=HENKA_INVALID_ENTITY)
    {
        record=henka_scene_get_entity_record(scene,player);
        if (!record || !record->has_sprite2d) return HENKA_ERROR_INVALID_ARGUMENT;
        if (record->parent!=HENKA_INVALID_ENTITY || (record->children.count!=0U) ||
            scene->linked_physics_ref_count || scene->linked_physics2d_owner ||
            henka_scene_is_entity_transform_locked(scene,player)) return HENKA_ERROR_INVALID_STATE;
        if (!henka_transform_is_valid(*transform)) return HENKA_ERROR_INVALID_ARGUMENT;
        next=henka_transform_sanitize(*transform);
        if (!henka_scene_world_transform_is_valid(record, player, next, false))
            return HENKA_ERROR_INVALID_ARGUMENT;
        henka_sprite2d_item item=henka_scene_sprite2d_item(record,player,sprite);
        item.world=next;
        const henka_result r=henka_sprite2d_validate_item(&item);
        if (r!=HENKA_SUCCESS) return r;
        pose_changed=!henka_scene_transform_equal(record->local_transform,next) ||
            !henka_scene_transform_equal(record->transform,next);
        sprite_changed=!henka_scene_sprite2d_equal(&record->sprite2d,sprite);
    }
    henka_scene_entity_record* records[HENKA_SCENE_FRAME2D_MAX_SPRITES];
    for (size_t i=0;i<count;++i)
    {
        if (updates[i].entity==player) return HENKA_ERROR_INVALID_ARGUMENT;
        for (size_t j=0;j<i;++j)
            if (updates[i].entity==updates[j].entity) return HENKA_ERROR_INVALID_ARGUMENT;
        records[i]=henka_scene_get_entity_record(scene,updates[i].entity);
        if (!records[i] || !records[i]->has_sprite2d) return HENKA_ERROR_INVALID_ARGUMENT;
        const henka_sprite2d_item item=henka_scene_sprite2d_item(records[i],updates[i].entity,&updates[i].sprite);
        const henka_result r=henka_sprite2d_validate_item(&item);
        if (r!=HENKA_SUCCESS) return r;
        if (!henka_scene_sprite2d_equal(&records[i]->sprite2d,&updates[i].sprite)) other_changed=true;
    }
    henka_scene_entity_record* pose_records[HENKA_SCENE_FRAME2D_MAX_POSES];
    henka_transform prepared[HENKA_SCENE_FRAME2D_MAX_POSES];
    bool moving=false;
    if (pose_count && (scene->linked_physics_ref_count || scene->linked_physics2d_owner))
        return HENKA_ERROR_INVALID_STATE;
    for (size_t i=0;i<pose_count;++i)
    {
        const henka_entity entity=poses[i].entity;
        if (entity==player || !henka_transform_is_valid(poses[i].transform)) return HENKA_ERROR_INVALID_ARGUMENT;
        for (size_t j=0;j<i;++j)
            if (poses[j].entity==entity) return HENKA_ERROR_INVALID_ARGUMENT;
        pose_records[i]=henka_scene_get_entity_record(scene,entity);
        if (!pose_records[i]) return HENKA_ERROR_INVALID_ARGUMENT;
        if (pose_records[i]->parent!=HENKA_INVALID_ENTITY || (pose_records[i]->children.count!=0U) ||
            henka_scene_is_entity_transform_locked(scene,entity)) return HENKA_ERROR_INVALID_STATE;
        prepared[i]=henka_transform_sanitize(poses[i].transform);
        if (!henka_scene_world_transform_is_valid(pose_records[i], entity, prepared[i], false))
            return HENKA_ERROR_INVALID_ARGUMENT;
        if (pose_records[i]->has_sprite2d)
        {
            const henka_scene_sprite2d* appearance=&pose_records[i]->sprite2d;
            for (size_t j=0;j<count;++j)
                if (updates[j].entity==entity) {appearance=&updates[j].sprite;break;}
            henka_sprite2d_item item=henka_scene_sprite2d_item(pose_records[i],entity,appearance);
            item.world=prepared[i];
            const henka_result r=henka_sprite2d_validate_item(&item);
            if (r!=HENKA_SUCCESS) return r;
        }
        if (!henka_scene_transform_equal(pose_records[i]->local_transform,prepared[i]) ||
            !henka_scene_transform_equal(pose_records[i]->transform,prepared[i])) moving=true;
    }
    const bool changed=pose_changed || sprite_changed || other_changed || moving;
    const bool camera_changed=camera && (!scene->has_camera || !henka_camera_equal(&scene->camera,camera));
    if (changed && !henka_scene_render_revision_available(scene)) return HENKA_ERROR_LIMIT;
    if (camera_changed && !henka_scene_camera_revision_available(scene)) return HENKA_ERROR_LIMIT;
    if (pose_changed)
    {
        record->local_transform=next;
        henka_scene_apply_hierarchy_subtree(scene,player,next);
    }
    if (moving)
        for (size_t i=0;i<pose_count;++i)
            if (!henka_scene_transform_equal(pose_records[i]->local_transform,prepared[i]) ||
                !henka_scene_transform_equal(pose_records[i]->transform,prepared[i]))
            {
                pose_records[i]->local_transform=prepared[i];
                henka_scene_apply_hierarchy_subtree(scene,poses[i].entity,prepared[i]);
            }
    if (sprite_changed) record->sprite2d=*sprite;
    if (other_changed)
        for (size_t i=0;i<count;++i) records[i]->sprite2d=updates[i].sprite;
    if (camera_changed) {scene->camera=*camera;scene->has_camera=true;}
    if (changed) (void)henka_scene_bump_render_revision(scene);
    else if (camera_changed) (void)henka_scene_bump_camera_revision(scene);
    return HENKA_SUCCESS;
}

henka_result henka_scene_apply_2d_frame(henka_scene* scene,henka_entity player,
    const henka_transform* transform,const henka_scene_sprite2d* sprite,const henka_camera* camera,
    const henka_scene_frame2d_sprite_update* updates,size_t count)
{
    return henka_scene_apply_2d_frame_with_poses(scene,player,transform,sprite,camera,updates,count,NULL,0U);
}

henka_result henka_scene_apply_player2d_frame(henka_scene* scene,henka_entity entity,
    const henka_transform* transform,const henka_scene_sprite2d* sprite,const henka_camera* camera)
{
    if (entity==HENKA_INVALID_ENTITY) return HENKA_ERROR_INVALID_ARGUMENT;
    return henka_scene_apply_2d_frame(scene,entity,transform,sprite,camera,NULL,0U);
}

henka_result henka_scene_set_entity_sprite2d(henka_scene* scene, henka_entity entity,
    const henka_scene_sprite2d* sprite)
{
    henka_scene_entity_record* record = henka_scene_get_entity_record(scene,entity);
    if (record == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    if (sprite != NULL)
    {
        henka_sprite2d_item item = henka_scene_sprite2d_item(record,entity,sprite);
        henka_result result = henka_sprite2d_validate_item(&item);
        if (result != HENKA_SUCCESS) return result;
        if (record->has_sprite2d && henka_scene_sprite2d_equal(&record->sprite2d,sprite))
            return HENKA_SUCCESS;
    }
    else if (!record->has_sprite2d) return HENKA_SUCCESS;

    if (!henka_scene_render_revision_available(scene)) return HENKA_ERROR_LIMIT;
    record->sprite2d = sprite != NULL ? *sprite : (henka_scene_sprite2d){0};
    record->has_sprite2d = sprite != NULL;
    (void)henka_scene_bump_render_revision(scene);
    return HENKA_SUCCESS;
}

bool henka_scene_has_entity_sprite2d(const henka_scene* scene, henka_entity entity)
{
    const henka_scene_entity_record* record = henka_scene_get_entity_record_const(scene,entity);
    return record != NULL && record->has_sprite2d;
}

henka_result henka_scene_get_entity_sprite2d(const henka_scene* scene, henka_entity entity,
    henka_scene_sprite2d* out_sprite)
{
    const henka_scene_entity_record* record = henka_scene_get_entity_record_const(scene,entity);
    if (record == NULL || out_sprite == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!record->has_sprite2d) return HENKA_ERROR_INVALID_STATE;
    *out_sprite = record->sprite2d;
    return HENKA_SUCCESS;
}

henka_result henka_scene_collect_sprite2d(const henka_scene* scene,
    henka_sprite2d_item* items, size_t capacity, size_t* out_count)
{
    size_t count = 0U;
    if (scene == NULL || scene->destroyed || out_count == NULL ||
        (items == NULL && capacity != 0U)) return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i = 0U; i < scene->entity_capacity; ++i)
    {
        const henka_scene_entity_record* record = &scene->entities[i];
        henka_sprite2d_item item;
        henka_result result;
        if (!record->active || !record->has_sprite2d) continue;
        if (count == HENKA_SPRITE2D_MAX_DRAWS) return HENKA_ERROR_LIMIT;
        item = henka_scene_sprite2d_item(record,henka_scene_make_entity(i,record->generation),
            &record->sprite2d);
        result = henka_sprite2d_validate_item(&item);
        if (result != HENKA_SUCCESS) return result;
        ++count;
    }
    *out_count = count;
    if (items == NULL) return HENKA_SUCCESS;
    if (capacity < count) return HENKA_ERROR_LIMIT;
    count = 0U;
    for (size_t i = 0U; i < scene->entity_capacity; ++i)
    {
        const henka_scene_entity_record* record = &scene->entities[i];
        if (!record->active || !record->has_sprite2d) continue;
        items[count++] = henka_scene_sprite2d_item(record,
            henka_scene_make_entity(i,record->generation),&record->sprite2d);
    }
    return HENKA_SUCCESS;
}

henka_result henka_scene_set_entity_transform(henka_scene* scene, henka_entity entity, henka_transform transform)
{
    return henka_scene_change_entity_transform(scene, entity, transform, false, NULL);
}

henka_result henka_scene_change_entity_transform(
    henka_scene* scene,
    henka_entity entity,
    henka_transform transform,
    bool dry_run,
    henka_transform* out_world)
{
    henka_scene_entity_record* record;
    const henka_scene_entity_record* parent_record;
    henka_transform local_transform;
    henka_transform sanitized_transform;
    henka_bounds world_bounds;

    record = henka_scene_get_entity_record(scene, entity);
    if (record == NULL || !henka_transform_is_valid(transform))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    sanitized_transform = henka_transform_sanitize(transform);
    if (record->has_local_bounds &&
        !henka_scene_try_transform_bounds(record->local_bounds, sanitized_transform, &world_bounds))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    parent_record = henka_scene_get_entity_record_const(scene, record->parent);
    if (record->parent == HENKA_INVALID_ENTITY)
    {
        local_transform = sanitized_transform;
    }
    else if (parent_record == NULL ||
        !henka_scene_try_world_to_local_transform(
            parent_record->transform,
            sanitized_transform,
            &local_transform))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    {
        const henka_result hierarchy_result =
            henka_scene_validate_hierarchy_subtree(scene, entity, sanitized_transform);
        if (hierarchy_result != HENKA_SUCCESS)
        {
            return hierarchy_result;
        }
    }
    const bool unchanged = henka_scene_transform_equal(record->transform, sanitized_transform) &&
        henka_scene_transform_equal(record->local_transform, local_transform);
    if (!unchanged && !henka_scene_render_revision_available(scene))
    {
        return HENKA_ERROR_LIMIT;
    }
    if (out_world != NULL)
    {
        *out_world = unchanged ? record->transform : sanitized_transform;
    }
    if (dry_run || unchanged)
    {
        return HENKA_SUCCESS;
    }

    record->local_transform = local_transform;
    henka_scene_apply_hierarchy_subtree(scene, entity, sanitized_transform);
    henka_scene_bump_render_revision(scene);
    return HENKA_SUCCESS;
}

henka_result henka_scene_set_entity_local_transform(
    henka_scene* scene,
    henka_entity entity,
    henka_transform transform)
{
    henka_scene_entity_record* record;
    const henka_scene_entity_record* parent_record;
    henka_transform sanitized_transform;
    henka_transform world_transform;

    record = henka_scene_get_entity_record(scene, entity);
    if (record == NULL || !henka_transform_is_valid(transform))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    sanitized_transform = henka_transform_sanitize(transform);
    parent_record = henka_scene_get_entity_record_const(scene, record->parent);
    if (record->parent == HENKA_INVALID_ENTITY)
    {
        world_transform = sanitized_transform;
    }
    else if (parent_record == NULL ||
        !henka_scene_transform_scale_is_uniform(parent_record->transform))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    else
    {
        world_transform = henka_scene_compose_hierarchy_transform(
            parent_record->transform,
            sanitized_transform);
    }
    {
        const henka_result hierarchy_result =
            henka_scene_validate_hierarchy_subtree(scene, entity, world_transform);
        if (hierarchy_result != HENKA_SUCCESS)
        {
            return hierarchy_result;
        }
    }
    if (henka_scene_transform_equal(record->transform, world_transform) &&
        henka_scene_transform_equal(record->local_transform, sanitized_transform))
    {
        return HENKA_SUCCESS;
    }
    if (!henka_scene_render_revision_available(scene))
    {
        return HENKA_ERROR_LIMIT;
    }

    record->local_transform = sanitized_transform;
    henka_scene_apply_hierarchy_subtree(scene, entity, world_transform);
    henka_scene_bump_render_revision(scene);
    return HENKA_SUCCESS;
}

henka_result henka_scene_set_entity_parent(
    henka_scene* scene,
    henka_entity entity,
    henka_entity parent,
    henka_scene_parenting_mode mode)
{
    return henka_scene_change_entity_parent(scene, entity, parent, mode, false, NULL);
}

henka_result henka_scene_change_entity_parent(
    henka_scene* scene,
    henka_entity entity,
    henka_entity parent,
    henka_scene_parenting_mode mode,
    bool dry_run,
    henka_transform* out_world)
{
    henka_scene_entity_record* record;
    const henka_scene_entity_record* parent_record;
    henka_transform local_transform;
    henka_transform world_transform;

    if (mode != HENKA_SCENE_PARENT_KEEP_LOCAL &&
        mode != HENKA_SCENE_PARENT_KEEP_WORLD)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    record = henka_scene_get_entity_record(scene, entity);
    if (record == NULL ||
        (parent != HENKA_INVALID_ENTITY &&
            henka_scene_get_entity_record_const(scene, parent) == NULL) ||
        !henka_scene_parent_chain_allows(scene, entity, parent))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if(record->interaction_proxy_parent!=HENKA_INVALID_ENTITY &&
        record->interaction_proxy_parent!=parent) return HENKA_ERROR_INVALID_STATE;
    parent_record = henka_scene_get_entity_record_const(scene, parent);
    if (parent_record != NULL &&
        !henka_scene_transform_scale_is_uniform(parent_record->transform))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if (mode == HENKA_SCENE_PARENT_KEEP_WORLD)
    {
        world_transform = record->transform;
        if (parent_record == NULL)
        {
            local_transform = world_transform;
        }
        else if (!henka_scene_try_world_to_local_transform(
                parent_record->transform,
                world_transform,
                &local_transform))
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    else
    {
        local_transform = record->local_transform;
        world_transform = parent_record == NULL
            ? local_transform
            : henka_scene_compose_hierarchy_transform(
                parent_record->transform,
                local_transform);
    }

    {
        const henka_result hierarchy_result =
            henka_scene_validate_hierarchy_subtree(scene, entity, world_transform);
        if (hierarchy_result != HENKA_SUCCESS)
        {
            return hierarchy_result;
        }
    }
    const bool unchanged = record->parent == parent &&
        henka_scene_transform_equal(record->transform, world_transform) &&
        henka_scene_transform_equal(record->local_transform, local_transform);
    if (!unchanged && !henka_scene_render_revision_available(scene))
    {
        return HENKA_ERROR_LIMIT;
    }
    if (out_world != NULL)
    {
        *out_world = unchanged ? record->transform : world_transform;
    }
    if (dry_run || unchanged)
    {
        return HENKA_SUCCESS;
    }

    if (record->parent != parent)
    {
        henka_scene_unlink_child(scene, record);
        henka_scene_link_child(scene, entity, record, parent);
    }
    record->local_transform = local_transform;
    henka_scene_apply_hierarchy_subtree(scene, entity, world_transform);
    henka_scene_bump_render_revision(scene);
    return HENKA_SUCCESS;
}

henka_result henka_scene_translate_entity(henka_scene* scene, henka_entity entity, henka_vec3 delta)
{
    henka_transform transform;

    if (!henka_is_finite_float(delta.x) || !henka_is_finite_float(delta.y) || !henka_is_finite_float(delta.z))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if (henka_scene_get_entity_transform(scene, entity, &transform) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    transform.position = henka_vec3_add(transform.position, delta);
    return henka_scene_set_entity_transform(scene, entity, transform);
}

henka_result henka_scene_rotate_entity(henka_scene* scene, henka_entity entity, henka_quat delta_rotation)
{
    henka_transform transform;

    if (!henka_is_finite_float(delta_rotation.x) ||
        !henka_is_finite_float(delta_rotation.y) ||
        !henka_is_finite_float(delta_rotation.z) ||
        !henka_is_finite_float(delta_rotation.w))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if (henka_scene_get_entity_transform(scene, entity, &transform) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    transform.rotation = henka_quat_multiply(delta_rotation, transform.rotation);
    return henka_scene_set_entity_transform(scene, entity, transform);
}

henka_result henka_scene_scale_entity(henka_scene* scene, henka_entity entity, henka_vec3 scale_multiplier)
{
    henka_transform transform;

    if (!henka_is_finite_float(scale_multiplier.x) ||
        !henka_is_finite_float(scale_multiplier.y) ||
        !henka_is_finite_float(scale_multiplier.z))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if (henka_scene_get_entity_transform(scene, entity, &transform) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    transform.scale.x *= scale_multiplier.x;
    transform.scale.y *= scale_multiplier.y;
    transform.scale.z *= scale_multiplier.z;
    return henka_scene_set_entity_transform(scene, entity, transform);
}

henka_result henka_scene_set_entity_mesh(henka_scene* scene, henka_entity entity, henka_mesh* mesh)
{
    henka_scene_entity_record* record;

    record = henka_scene_get_entity_record(scene, entity);
    if (record == NULL || mesh == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!henka_scene_render_revision_available(scene))
    {
        return HENKA_ERROR_LIMIT;
    }

    record->mesh = mesh;
    henka_scene_bump_render_revision(scene);
    return HENKA_SUCCESS;
}

henka_result henka_scene_set_geometry_batch(henka_scene* scene,
    const henka_scene_geometry_change* changes, size_t count)
{
    if (scene == NULL || scene->destroyed || count > scene->entity_count ||
        (count != 0U && changes == NULL)) return HENKA_ERROR_INVALID_ARGUMENT;
    if (count == 0U) return HENKA_SUCCESS;
    /* Validate the entire ordered set before publishing a single field. */
    for (size_t i = 0U; i < count; ++i)
    {
        const henka_scene_geometry_change* change = &changes[i];
        const henka_scene_entity_record* record = henka_scene_get_entity_record_const(scene, change->entity);
        henka_bounds world_bounds;
        if (record == NULL || change->mesh == NULL ||
            (i != 0U && changes[i-1U].entity >= change->entity) ||
            !henka_scene_bounds_are_valid(change->bounds) ||
            !henka_scene_try_transform_bounds(change->bounds, record->transform, &world_bounds))
            return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!henka_scene_render_revision_available(scene)) return HENKA_ERROR_LIMIT;
    for (size_t i = 0U; i < count; ++i)
    {
        henka_scene_entity_record* record=henka_scene_get_entity_record(scene, changes[i].entity);
        record->mesh=changes[i].mesh;
        record->local_bounds=changes[i].bounds;
        record->has_local_bounds=true;
    }
    (void)henka_scene_bump_render_revision(scene);
    return HENKA_SUCCESS;
}

henka_result henka_scene_clear_entity_mesh(henka_scene* scene, henka_entity entity)
{
    henka_scene_entity_record* record;

    record = henka_scene_get_entity_record(scene, entity);
    if (record == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!henka_scene_render_revision_available(scene))
    {
        return HENKA_ERROR_LIMIT;
    }
    record->mesh = NULL;
    henka_scene_bump_render_revision(scene);
    return HENKA_SUCCESS;
}

henka_result henka_scene_set_entity_material(henka_scene* scene, henka_entity entity, henka_material material)
{
    char* material_name;
    henka_scene_entity_record* record;
    henka_result result;

    record = henka_scene_get_entity_record(scene, entity);
    if (record == NULL || !henka_scene_material_is_valid(material))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!henka_scene_render_revision_available(scene))
    {
        return HENKA_ERROR_LIMIT;
    }

    material_name = NULL;
    if (material.name != NULL && material.name[0] != '\0')
    {
        result = henka_scene_duplicate_text(material.name, &material_name);
        if (result != HENKA_SUCCESS)
        {
            return result;
        }
    }

    henka_free(record->material_name);
    record->material_name = material_name;
    record->material = material;
    record->material.name = material_name != NULL ? material_name : "Material";
    if (record->material_asset != NULL)
    {
        record->material_asset_overridden = true;
    }
    henka_scene_bump_render_revision(scene);
    return HENKA_SUCCESS;
}

henka_result henka_scene_set_entity_material_asset(
    henka_scene* scene,
    henka_entity entity,
    const henka_material_asset* asset)
{
    henka_scene_entity_record* record;

    record = henka_scene_get_entity_record(scene, entity);
    if (record == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!henka_scene_render_revision_available(scene))
    {
        return HENKA_ERROR_LIMIT;
    }

    record->material_asset = asset;
    record->material_asset_revision = 0U;
    record->material_asset_overridden = false;
    henka_scene_bump_render_revision(scene);
    return HENKA_SUCCESS;
}

henka_result henka_scene_apply_material_asset_override(
    henka_scene* scene,
    henka_entity entity,
    const henka_material_asset* asset,
    henka_material material)
{
    char* material_name;
    henka_scene_entity_record* record;
    henka_result result;

    record = henka_scene_get_entity_record(scene, entity);
    if (record == NULL || asset == NULL || !henka_scene_material_is_valid(material))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!henka_scene_render_revision_available(scene))
    {
        return HENKA_ERROR_LIMIT;
    }

    /* Complete the only fallible operation before publishing any field or
     * revision change. The asset and its dependencies remain borrowed. */
    material_name = NULL;
    if (material.name != NULL && material.name[0] != '\0')
    {
        result = henka_scene_duplicate_text(material.name, &material_name);
        if (result != HENKA_SUCCESS)
        {
            return result;
        }
    }

    henka_free(record->material_name);
    record->material_name = material_name;
    record->material = material;
    record->material.name = material_name != NULL ? material_name : "Material";
    record->material_asset = asset;
    record->material_asset_revision = 0U;
    record->material_asset_overridden = true;
    henka_scene_bump_render_revision(scene);
    return HENKA_SUCCESS;
}

henka_result henka_scene_apply_material_asset(
    henka_scene* scene,
    henka_entity entity,
    const henka_material_asset* asset,
    henka_material material,
    uint64_t revision)
{
    henka_scene_entity_record* record;

    record = henka_scene_get_entity_record(scene, entity);
    if (record == NULL || asset == NULL || revision == 0U ||
        !henka_scene_material_is_valid(material))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!henka_scene_render_revision_available(scene))
    {
        return HENKA_ERROR_LIMIT;
    }

    /* The asset owns the stable name storage. This allocation-free refresh
     * path is safe to call from the frame lifecycle. */
    henka_free(record->material_name);
    record->material_name = NULL;
    record->material = material;
    record->material.name = material.name != NULL && material.name[0] != '\0'
        ? material.name
        : "Material";
    record->material_asset = asset;
    record->material_asset_revision = revision;
    record->material_asset_overridden = false;
    henka_scene_bump_render_revision(scene);
    return HENKA_SUCCESS;
}

henka_result henka_scene_get_material_asset_state(
    const henka_scene* scene,
    henka_entity entity,
    uint64_t* out_revision,
    bool* out_overridden)
{
    const henka_scene_entity_record* record;

    if (out_revision != NULL) *out_revision = 0U;
    if (out_overridden != NULL) *out_overridden = false;
    if (scene == NULL || out_revision == NULL || out_overridden == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    record = henka_scene_get_entity_record_const(scene, entity);
    if (record == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_revision = record->material_asset_revision;
    *out_overridden = record->material_asset_overridden;
    return HENKA_SUCCESS;
}

henka_result henka_scene_get_entity_material_asset_state(
    const henka_scene* scene,
    henka_entity entity,
    uint64_t* out_revision,
    bool* out_overridden)
{
    return henka_scene_get_material_asset_state(
        scene,
        entity,
        out_revision,
        out_overridden);
}

henka_result henka_scene_restore_material_asset_state(
    henka_scene* scene,
    henka_entity entity,
    const henka_material_asset* asset,
    uint64_t revision,
    bool overridden)
{
    henka_scene_entity_record* record = henka_scene_get_entity_record(scene, entity);

    if (record == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    record->material_asset = asset;
    record->material_asset_revision = revision;
    record->material_asset_overridden = overridden;
    return HENKA_SUCCESS;
}

henka_result henka_scene_set_entity_name(henka_scene* scene, henka_entity entity, const char* name)
{
    char* copy;
    henka_scene_entity_record* record;
    henka_result result;

    record = henka_scene_get_entity_record(scene, entity);
    if (record == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    result = henka_scene_duplicate_text(name, &copy);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    henka_free(record->name);
    record->name = copy;
    return HENKA_SUCCESS;
}

henka_result henka_scene_set_entity_tag(henka_scene* scene, henka_entity entity, const char* tag)
{
    char* copy;
    henka_scene_entity_record* record;
    henka_result result;

    record = henka_scene_get_entity_record(scene, entity);
    if (record == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    result = henka_scene_duplicate_text(tag, &copy);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    henka_free(record->tag);
    record->tag = copy;
    return HENKA_SUCCESS;
}

henka_result henka_scene_set_entity_visible(henka_scene* scene, henka_entity entity, bool visible)
{
    henka_scene_entity_record* record;

    record = henka_scene_get_entity_record(scene, entity);
    if (record == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if (record->visible != visible)
    {
        if (!henka_scene_render_revision_available(scene))
        {
            return HENKA_ERROR_LIMIT;
        }
        henka_scene_publish_visibility(scene, record, visible);
    }
    return HENKA_SUCCESS;
}

henka_result henka_scene_set_entity_renderer_enabled(
    henka_scene* scene,
    henka_entity entity,
    bool enabled)
{
    henka_scene_entity_record* record;

    record = henka_scene_get_entity_record(scene, entity);
    if (record == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if (record->renderer_enabled != enabled)
    {
        if (!henka_scene_render_revision_available(scene))
        {
            return HENKA_ERROR_LIMIT;
        }
        record->renderer_enabled = enabled;
        henka_scene_bump_render_revision(scene);
    }
    return HENKA_SUCCESS;
}

henka_result henka_scene_set_entity_local_bounds(henka_scene* scene, henka_entity entity, henka_bounds bounds)
{
    henka_scene_entity_record* record;
    henka_bounds world_bounds;

    record = henka_scene_get_entity_record(scene, entity);
    if (record == NULL || !henka_scene_bounds_are_valid(bounds) ||
        !henka_scene_try_transform_bounds(bounds, record->transform, &world_bounds))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!henka_scene_render_revision_available(scene))
    {
        return HENKA_ERROR_LIMIT;
    }

    record->local_bounds = bounds;
    record->has_local_bounds = true;
    henka_scene_bump_render_revision(scene);
    return HENKA_SUCCESS;
}

henka_result henka_scene_clear_entity_local_bounds(henka_scene* scene, henka_entity entity)
{
    henka_scene_entity_record* record;

    record = henka_scene_get_entity_record(scene, entity);
    if (record == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!henka_scene_render_revision_available(scene))
    {
        return HENKA_ERROR_LIMIT;
    }

    record->has_local_bounds = false;
    record->local_bounds = (henka_bounds){{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}};
    henka_scene_bump_render_revision(scene);
    return HENKA_SUCCESS;
}

henka_result henka_scene_set_entity_interaction(henka_scene* scene, henka_entity entity, const henka_interaction_desc* interaction)
{
    henka_scene_entity_record* record;
    char* prompt_copy;
    henka_result result;

    record = henka_scene_get_entity_record(scene, entity);
    if (record == NULL || interaction == NULL ||
        !henka_is_finite_float(interaction->max_distance) ||
        interaction->max_distance < 0.0f ||
        (interaction->enabled && record->interaction_proxy_parent!=HENKA_INVALID_ENTITY))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!henka_scene_render_revision_available(scene))
    {
        return HENKA_ERROR_LIMIT;
    }

    result = henka_scene_duplicate_text(interaction->prompt, &prompt_copy);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    henka_free(record->interaction_prompt);
    record->interaction_prompt = prompt_copy;
    record->interaction = *interaction;
    record->interaction.prompt = prompt_copy;
    henka_scene_bump_render_revision(scene);
    return HENKA_SUCCESS;
}

henka_result henka_scene_set_entity_interaction_proxy_parent(henka_scene* scene,
    henka_entity entity,henka_entity parent)
{
    henka_scene_entity_record* record=henka_scene_get_entity_record(scene,entity);
    if(!record || !henka_scene_interaction_proxy_valid(scene,record,record->interaction.enabled,parent))
        return HENKA_ERROR_INVALID_ARGUMENT;
    if(record->interaction_proxy_parent==parent) return HENKA_SUCCESS;
    if(!henka_scene_render_revision_available(scene)) return HENKA_ERROR_LIMIT;
    record->interaction_proxy_parent=parent;
    henka_scene_bump_render_revision(scene);
    return HENKA_SUCCESS;
}

henka_result henka_scene_set_entity_flags(henka_scene* scene, henka_entity entity, uint32_t flags)
{
    henka_scene_entity_record* record;

    record = henka_scene_get_entity_record(scene, entity);
    if (record == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!henka_scene_render_revision_available(scene))
    {
        return HENKA_ERROR_LIMIT;
    }

    const bool helper_changed = ((record->flags ^ flags) & HENKA_SCENE_ENTITY_FLAG_HELPER) != 0U;
    record->flags = flags;
    henka_scene_bump_render_revision(scene);
    if (helper_changed) record->selection_revision = scene->content_revision;
    return HENKA_SUCCESS;
}

bool henka_scene_is_entity_helper(const henka_scene* scene, henka_entity entity)
{
    const henka_scene_entity_record* record;

    record = henka_scene_get_entity_record_const(scene, entity);
    if (record == NULL)
    {
        return false;
    }

    return (record->flags & HENKA_SCENE_ENTITY_FLAG_HELPER) != 0U;
}

bool henka_scene_is_entity_transform_locked(const henka_scene* scene, henka_entity entity)
{
    const henka_scene_entity_record* record;

    record = henka_scene_get_entity_record_const(scene, entity);
    if (record == NULL)
    {
        return false;
    }

    return (record->flags & HENKA_SCENE_ENTITY_FLAG_TRANSFORM_LOCKED) != 0U;
}

henka_interaction_result henka_scene_can_interact(const henka_scene* scene, henka_entity entity, henka_vec3 observer_position)
{
    const henka_scene_entity_record* record;
    float distance;

    record = henka_scene_get_entity_record_const(scene, entity);
    if (record == NULL || !henka_scene_vec3_is_finite(observer_position))
    {
        return HENKA_INTERACTION_RESULT_UNAVAILABLE;
    }

    if (!record->interaction.enabled)
    {
        return HENKA_INTERACTION_RESULT_DISABLED;
    }

    distance = henka_vec3_length(henka_vec3_subtract(record->transform.position, observer_position));
    if (distance > record->interaction.max_distance)
    {
        return HENKA_INTERACTION_RESULT_OUT_OF_RANGE;
    }

    return HENKA_INTERACTION_RESULT_AVAILABLE;
}

/* The broad phase is shared by the ordinary picker and the availability-
 * only preflight. It must never discard a possible exact gameplay target. */
static bool henka_scene_pick_record_bounds(const henka_scene_entity_record* record,
    size_t index, henka_ray ray, henka_entity excluded, bool interaction_query,
    float* out_distance)
{
    henka_bounds world_bounds;
    if (!record->active || !record->visible || !record->has_local_bounds ||
        (record->flags & HENKA_SCENE_ENTITY_FLAG_HELPER) != 0U ||
        henka_scene_make_entity(index,record->generation)==excluded ||
        (interaction_query && !record->renderer_enabled && !record->interaction.enabled))
        return false;
    return henka_scene_try_transform_bounds(record->local_bounds,record->transform,&world_bounds) &&
        henka_scene_ray_intersects_bounds(ray,world_bounds,FLT_MAX,out_distance);
}

static henka_result henka_scene_pick_entity_excluding(const henka_scene* scene, henka_ray ray,
    henka_entity excluded, bool interaction_query, henka_entity* out_entity, float* out_distance)
{
    float best_distance;
    size_t index;
    bool found;

    if (out_entity == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    *out_entity = HENKA_INVALID_ENTITY;
    if (out_distance != NULL)
    {
        *out_distance = 0.0f;
    }

    if (scene == NULL ||
        !henka_scene_vec3_is_finite(ray.origin) ||
        !henka_scene_vec3_is_finite(ray.direction))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    ray.direction = henka_vec3_normalize(ray.direction);
    if (henka_vec3_length(ray.direction) <= 0.000001f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    best_distance = FLT_MAX;
    found = false;
    for (index = 0U; index < scene->entity_capacity; ++index)
    {
        float distance;
        const henka_scene_entity_record* record = &scene->entities[index];

        if (!henka_scene_pick_record_bounds(record,index,ray,excluded,interaction_query,&distance))
            continue;

#if !defined(HENKA_RUNTIME_HEADLESS)
        /* Bounds are broad phase only for rendered gameplay geometry. An
         * explicit renderer-disabled target remains an authored proxy. */
        if (interaction_query && record->renderer_enabled && record->mesh != NULL)
        {
            if (found && distance>=best_distance) continue;
            const henka_vec3 camera_position=scene->has_camera?scene->camera.position:ray.origin;
            bool hit=false;
            const henka_result result=henka_opengl_scene_interaction_mesh_hit(record,camera_position,
                ray,found?best_distance:FLT_MAX,&hit,&distance);
            if (result!=HENKA_SUCCESS) return result;
            if (!hit) continue;
        }
#endif
        if (!found || distance < best_distance)
        {
            best_distance = distance;
            *out_entity = henka_scene_make_entity(
                index,
                scene->entities[index].generation);
            found = true;
        }
    }

    if (!found)
    {
        return HENKA_ERROR_UNKNOWN;
    }

    if (out_distance != NULL)
    {
        *out_distance = best_distance;
    }

    return HENKA_SUCCESS;
}


henka_result henka_scene_pick_entity(const henka_scene* scene, henka_ray ray,
    henka_entity* out_entity, float* out_distance)
{
    return henka_scene_pick_entity_excluding(scene, ray, HENKA_INVALID_ENTITY, false, out_entity, out_distance);
}

#if defined(HENKA_RUNTIME_HEADLESS)
/* Headless callers share the scene API but cannot read evaluated GPU mesh
 * geometry. Fail closed rather than claiming unobstructed visibility. */
henka_result henka_scene_test_opaque_occlusion(
    const henka_scene* scene, const henka_camera* camera, henka_entity target,
    henka_entity excluded, henka_scene_occlusion_sample* samples, size_t count)
{
    (void)excluded;
    if (scene == NULL || !henka_camera_is_valid(camera) ||
        !henka_scene_is_entity_valid(scene, target) || (count > 0U && samples == NULL))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (size_t i = 0U; i < count; ++i)
    {
        samples[i].occluded = true;
    }
    return HENKA_ERROR_RENDERER;
}
#endif

/* The nearest geometry remains the blocker. Resolve only the independently
 * authored, generation-checked direct parent, never ancestors or siblings. */
static henka_interaction_result henka_scene_resolve_interaction_hit(const henka_scene* scene,
    henka_entity hit,henka_entity excluded,henka_vec3 observer,henka_entity* out_target)
{
    const henka_scene_entity_record* record=henka_scene_get_entity_record_const(scene,hit);
    if(!record) return HENKA_INTERACTION_RESULT_UNAVAILABLE;
    henka_entity target=hit;
    if(record->interaction_proxy_parent!=HENKA_INVALID_ENTITY)
    {
        target=record->interaction_proxy_parent;
#if !defined(HENKA_RUNTIME_HEADLESS)
        /* Decorative delegation in a graphical scene requires an actual
         * rendered mesh. Ordinary mesh-less blockers keep legacy semantics. */
        if(record->mesh==NULL) return HENKA_INTERACTION_RESULT_UNAVAILABLE;
#endif
        if(!record->visible || !record->renderer_enabled || target==excluded ||
            !henka_scene_interaction_proxy_valid(scene,record,record->interaction.enabled,target))
            return HENKA_INTERACTION_RESULT_UNAVAILABLE;
        const henka_scene_entity_record* owner=henka_scene_get_entity_record_const(scene,target);
        if(!owner || !owner->visible) return HENKA_INTERACTION_RESULT_UNAVAILABLE;
    }
    const henka_interaction_result result=henka_scene_can_interact(scene,target,observer);
    if(result==HENKA_INTERACTION_RESULT_AVAILABLE) *out_target=target;
    return result;
}

henka_interaction_result henka_scene_query_interaction(
    const henka_scene* scene, henka_ray ray, henka_entity excluded_actor,
    henka_vec3 observer_position, henka_entity* out_target)
{
    henka_entity hit = HENKA_INVALID_ENTITY;
    if (out_target == NULL) return HENKA_INTERACTION_RESULT_UNAVAILABLE;
    *out_target = HENKA_INVALID_ENTITY;
    if (scene == NULL || !henka_scene_vec3_is_finite(observer_position) ||
        (excluded_actor != HENKA_INVALID_ENTITY && !henka_scene_is_entity_valid(scene, excluded_actor)) ||
        henka_scene_pick_entity_excluding(scene, ray, excluded_actor, true, &hit, NULL) != HENKA_SUCCESS)
        return HENKA_INTERACTION_RESULT_UNAVAILABLE;
    return henka_scene_resolve_interaction_hit(scene,hit,excluded_actor,observer_position,out_target);
}

bool henka_scene_find_available_interaction(const henka_scene* scene,henka_ray ray,
    henka_entity excluded_actor,henka_vec3 observer_position,henka_entity* out_target)
{
    if (out_target==NULL) return false;
    *out_target=HENKA_INVALID_ENTITY;
    if (scene==NULL || !henka_scene_vec3_is_finite(observer_position) ||
        !henka_scene_vec3_is_finite(ray.origin) || !henka_scene_vec3_is_finite(ray.direction) ||
        (excluded_actor!=HENKA_INVALID_ENTITY && !henka_scene_is_entity_valid(scene,excluded_actor)))
        return false;
    /* Match the exact resolver's normalization. Pass the original ray to
     * the exact resolver so its floating-point tie policy is unchanged. */
    henka_ray broad_ray=ray;
    broad_ray.direction=henka_vec3_normalize(ray.direction);
    if (henka_vec3_length(broad_ray.direction)<=0.000001f) return false;
    for (size_t i=0U;i<scene->entity_capacity;++i)
    {
        const henka_scene_entity_record* record=&scene->entities[i];
        if (!record->active || (!record->interaction.enabled &&
            record->interaction_proxy_parent==HENKA_INVALID_ENTITY)) continue;
        const henka_entity id=henka_scene_make_entity(i,record->generation);
        henka_entity effective=HENKA_INVALID_ENTITY;
        if (henka_scene_resolve_interaction_hit(scene,id,excluded_actor,observer_position,&effective)!=
            HENKA_INTERACTION_RESULT_AVAILABLE) continue;
        float distance=0.0f;
        if (!henka_scene_pick_record_bounds(record,i,broad_ray,excluded_actor,true,&distance))
            continue;
        /* A possible target requires the exact nearer blocker/triangle
         * query, including failure handling and stable winner selection. */
        return henka_scene_query_interaction(scene,ray,excluded_actor,observer_position,out_target)==
            HENKA_INTERACTION_RESULT_AVAILABLE;
    }
    return false;
}

henka_result henka_scene_set_camera(henka_scene* scene, const henka_camera* camera)
{
    if (scene == NULL || !henka_camera_is_valid(camera))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (scene->has_camera && henka_camera_equal(&scene->camera, camera))
    {
        return HENKA_SUCCESS;
    }
    if (!henka_scene_camera_revision_available(scene))
    {
        return HENKA_ERROR_LIMIT;
    }

    scene->camera = *camera;
    scene->has_camera = true;
    henka_scene_bump_camera_revision(scene);
    return HENKA_SUCCESS;
}

henka_result henka_scene_get_camera(
    const henka_scene* scene,
    henka_camera* out_camera)
{
    if (out_camera != NULL)
    {
        memset(out_camera, 0, sizeof(*out_camera));
    }
    if (scene == NULL || out_camera == NULL || !scene->has_camera)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    *out_camera = scene->camera;
    return HENKA_SUCCESS;
}

henka_result henka_scene_set_render_settings(
    henka_scene* scene,
    henka_scene_render_settings settings)
{
    henka_scene_render_settings normalized = settings;
    if (henka_scene_render_settings_validate(&settings) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    normalized.light_direction = henka_vec3_normalize(settings.light_direction);
    if (scene == NULL || !henka_scene_render_revision_available(scene))
    {
        return scene == NULL ? HENKA_ERROR_INVALID_ARGUMENT : HENKA_ERROR_LIMIT;
    }
    if (scene->light_direction.x == normalized.light_direction.x &&
        scene->light_direction.y == normalized.light_direction.y &&
        scene->light_direction.z == normalized.light_direction.z &&
        scene->light_color.x == normalized.light_color.x &&
        scene->light_color.y == normalized.light_color.y &&
        scene->light_color.z == normalized.light_color.z &&
        scene->light_intensity == normalized.light_intensity &&
        scene->ambient_color.x == normalized.ambient_color.x &&
        scene->ambient_color.y == normalized.ambient_color.y &&
        scene->ambient_color.z == normalized.ambient_color.z &&
        scene->fog.enabled == normalized.fog.enabled &&
        scene->fog.mode == normalized.fog.mode &&
        scene->fog.color.x == normalized.fog.color.x &&
        scene->fog.color.y == normalized.fog.color.y &&
        scene->fog.color.z == normalized.fog.color.z &&
        scene->fog.start_distance == normalized.fog.start_distance &&
        scene->fog.end_distance == normalized.fog.end_distance &&
        scene->fog.density == normalized.fog.density)
    {
        return HENKA_SUCCESS;
    }
    scene->light_direction = normalized.light_direction;
    scene->light_color = normalized.light_color;
    scene->light_intensity = normalized.light_intensity;
    scene->ambient_color = normalized.ambient_color;
    scene->fog = normalized.fog;
    henka_scene_bump_render_revision(scene);
    return HENKA_SUCCESS;
}

henka_result henka_scene_get_render_settings(
    const henka_scene* scene,
    henka_scene_render_settings* out_settings)
{
    if (out_settings != NULL)
    {
        memset(out_settings, 0, sizeof(*out_settings));
    }
    if (scene == NULL || out_settings == NULL || scene->destroyed)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    out_settings->light_direction = scene->light_direction;
    out_settings->light_color = scene->light_color;
    out_settings->light_intensity = scene->light_intensity;
    out_settings->ambient_color = scene->ambient_color;
    out_settings->fog = scene->fog;
    return HENKA_SUCCESS;
}

void henka_scene_set_light_direction(henka_scene* scene, henka_vec3 light_direction)
{
    henka_vec3 normalized_direction;

    if (scene == NULL ||
        !henka_is_finite_float(light_direction.x) ||
        !henka_is_finite_float(light_direction.y) ||
        !henka_is_finite_float(light_direction.z))
    {
        return;
    }
    if (!henka_scene_render_revision_available(scene))
    {
        return;
    }

    /* Match the render-settings validation contract before normalization. */
    if (henka_vec3_length(light_direction) <= 0.000001f)
    {
        return;
    }
    normalized_direction = henka_vec3_normalize(light_direction);
    scene->light_direction = normalized_direction;
    henka_scene_bump_render_revision(scene);
}

void henka_scene_set_light_color(henka_scene* scene, henka_vec3 light_color)
{
    if (scene != NULL && henka_scene_render_revision_available(scene) &&
        henka_is_finite_float(light_color.x) &&
        henka_is_finite_float(light_color.y) && henka_is_finite_float(light_color.z) &&
        light_color.x >= 0.0f && light_color.y >= 0.0f && light_color.z >= 0.0f &&
        light_color.x <= 1.0f && light_color.y <= 1.0f && light_color.z <= 1.0f)
    {
        scene->light_color = light_color;
        henka_scene_bump_render_revision(scene);
    }
}

void henka_scene_set_light_intensity(henka_scene* scene, float light_intensity)
{
    if (scene != NULL && henka_scene_render_revision_available(scene) &&
        henka_is_finite_float(light_intensity) && light_intensity >= 0.0f && light_intensity <= 10000.0f)
    {
        scene->light_intensity = light_intensity;
        henka_scene_bump_render_revision(scene);
    }
}

void henka_scene_set_ambient_color(henka_scene* scene, henka_vec3 ambient_color)
{
    if (scene != NULL && henka_scene_render_revision_available(scene) &&
        henka_is_finite_float(ambient_color.x) &&
        henka_is_finite_float(ambient_color.y) &&
        henka_is_finite_float(ambient_color.z) &&
        ambient_color.x >= 0.0f && ambient_color.y >= 0.0f && ambient_color.z >= 0.0f &&
        ambient_color.x <= 16.0f && ambient_color.y <= 16.0f && ambient_color.z <= 16.0f)
    {
        scene->ambient_color = ambient_color;
        henka_scene_bump_render_revision(scene);
    }
}

henka_vec3 henka_scene_environment_evaluate_sun_direction(
    const henka_scene_environment_desc* environment)
{
    if (environment == NULL)
    {
        return (henka_vec3){0.0f, -1.0f, 0.0f};
    }
    if (!environment->sun.manual_direction &&
        isfinite(environment->time_of_day_hours))
    {
        const float pi = 3.14159265358979323846f;
        const float phase = (environment->time_of_day_hours - 6.0f) * pi / 12.0f;
        const float elevation = sinf(phase);
        const float horizontal = sqrtf(fmaxf(0.0f, 1.0f - elevation * elevation));
        const float azimuth = environment->time_of_day_hours * pi / 12.0f;
        return (henka_vec3){
            cosf(azimuth) * horizontal,
            -elevation,
            sinf(azimuth) * horizontal};
    }
    {
        return henka_vec3_length(environment->sun.direction) > 0.000001f ?
            henka_vec3_normalize(environment->sun.direction) :
            (henka_vec3){0.0f, -1.0f, 0.0f};
    }
}

henka_scene_cloud_desc henka_scene_cloud_default(void)
{
    return (henka_scene_cloud_desc){
        false, 0.55f, 1.5f, 1200.0f, 600.0f, 1800.0f,
        {12.0f, 4.0f}, {0.0f, 0.0f}, 0.7f};
}

static bool henka_scene_cloud_is_empty(const henka_scene_cloud_desc* cloud)
{
    return !cloud->enabled && cloud->coverage == 0.0f &&
        cloud->density == 0.0f && cloud->base_height == 0.0f &&
        cloud->thickness == 0.0f && cloud->horizontal_scale == 0.0f &&
        cloud->wind.x == 0.0f && cloud->wind.y == 0.0f &&
        cloud->offset.x == 0.0f && cloud->offset.y == 0.0f &&
        cloud->shadow_strength == 0.0f;
}

bool henka_scene_cloud_validate(const henka_scene_cloud_desc* cloud)
{
    if (cloud == NULL)
        return false;
    if (henka_scene_cloud_is_empty(cloud))
        return true;
    return isfinite(cloud->coverage) && cloud->coverage >= 0.0f &&
        cloud->coverage <= 1.0f &&
        isfinite(cloud->density) && cloud->density >= 0.0f && cloud->density <= 8.0f &&
        isfinite(cloud->base_height) && cloud->base_height >= -100000.0f &&
        cloud->base_height <= 100000.0f &&
        isfinite(cloud->thickness) && cloud->thickness >= 1.0f &&
        cloud->thickness <= 100000.0f &&
        isfinite(cloud->horizontal_scale) && cloud->horizontal_scale >= 1.0f &&
        cloud->horizontal_scale <= 100000.0f &&
        isfinite(cloud->wind.x) && fabsf(cloud->wind.x) <= 1000.0f &&
        isfinite(cloud->wind.y) && fabsf(cloud->wind.y) <= 1000.0f &&
        isfinite(cloud->offset.x) && cloud->offset.x >= 0.0f && cloud->offset.x < 256.0f &&
        isfinite(cloud->offset.y) && cloud->offset.y >= 0.0f && cloud->offset.y < 256.0f &&
        isfinite(cloud->shadow_strength) && cloud->shadow_strength >= 0.0f &&
        cloud->shadow_strength <= 1.0f;
}

static float henka_scene_wrap_environment_phase(double value, double period)
{
    double wrapped = fmod(value, period);
    float result;
    if (wrapped < 0.0)
        wrapped += period;
    result = (float)wrapped;
    return result >= (float)period ? 0.0f : result;
}

static void henka_scene_rebase_clouds(henka_scene* scene, henka_vec2 offset)
{
    if (scene->environment.clouds.offset.x != offset.x) scene->cloud_carry[0] = 0.0;
    if (scene->environment.clouds.offset.y != offset.y) scene->cloud_carry[1] = 0.0;
}

henka_result henka_scene_set_environment(
    henka_scene* scene,
    henka_scene_environment_desc environment)
{
    henka_scene_environment_desc defaults;
    float sun_direction_length;

    /* Preserve source compatibility for callers that used the original
     * six-field aggregate initializer before environment authority gained
     * procedural/time fields. An explicit new descriptor should come from
     * henka_scene_environment_default(), so zero remains a valid authored
     * value for individual scattering controls. */
    if (environment.day_length_seconds == 0.0f &&
        environment.time_of_day_hours == 0.0f &&
        environment.time_scale == 0.0f &&
        environment.mode == HENKA_SCENE_ENVIRONMENT_GRADIENT &&
        !environment.time_of_day_enabled &&
        !environment.sun.enabled &&
        !environment.moon.enabled &&
        !environment.stars.enabled &&
        environment.atmosphere.rayleigh_scattering == 0.0f &&
        environment.atmosphere.mie_scattering == 0.0f &&
        environment.atmosphere.mie_anisotropy == 0.0f &&
        environment.atmosphere.density == 0.0f &&
        environment.atmosphere.turbidity == 0.0f &&
        environment.atmosphere.ozone_absorption == 0.0f &&
        environment.atmosphere.atmosphere_height == 0.0f &&
        environment.atmosphere.planet_radius == 0.0f &&
        environment.atmosphere.ground_albedo.x == 0.0f &&
        environment.atmosphere.ground_albedo.y == 0.0f &&
        environment.atmosphere.ground_albedo.z == 0.0f &&
        environment.atmosphere.horizon_intensity == 0.0f)
    {
        defaults = henka_scene_environment_default();
        environment.mode = environment.hdr_texture != NULL ?
            HENKA_SCENE_ENVIRONMENT_HDRI : HENKA_SCENE_ENVIRONMENT_GRADIENT;
        environment.atmosphere = defaults.atmosphere;
        environment.sun = defaults.sun;
        environment.moon = defaults.moon;
        environment.stars = defaults.stars;
        environment.time_of_day_hours = defaults.time_of_day_hours;
        environment.day_length_seconds = defaults.day_length_seconds;
        environment.time_scale = defaults.time_scale;
        environment.time_of_day_enabled = defaults.time_of_day_enabled;
    }

    if (scene == NULL ||
        !henka_scene_cloud_validate(&environment.clouds) ||
        !isfinite(environment.moon_dark_fraction) ||
        environment.moon_dark_fraction < 0.0f || environment.moon_dark_fraction > 1.0f ||
        !isfinite(environment.aerial_perspective_density) ||
        environment.aerial_perspective_density < 0.0f ||
        environment.aerial_perspective_density > 0.1f ||
        !henka_is_finite_float(environment.ground_color.x) ||
        !henka_is_finite_float(environment.ground_color.y) ||
        !henka_is_finite_float(environment.ground_color.z) ||
        !henka_is_finite_float(environment.horizon_color.x) ||
        !henka_is_finite_float(environment.horizon_color.y) ||
        !henka_is_finite_float(environment.horizon_color.z) ||
        !henka_is_finite_float(environment.zenith_color.x) ||
        !henka_is_finite_float(environment.zenith_color.y) ||
        !henka_is_finite_float(environment.zenith_color.z) ||
        !henka_is_finite_float(environment.intensity) ||
        !henka_is_finite_float(environment.hdr_rotation) ||
        environment.ground_color.x < 0.0f || environment.ground_color.x > 16.0f ||
        environment.ground_color.y < 0.0f || environment.ground_color.y > 16.0f ||
        environment.ground_color.z < 0.0f || environment.ground_color.z > 16.0f ||
        environment.horizon_color.x < 0.0f || environment.horizon_color.x > 16.0f ||
        environment.horizon_color.y < 0.0f || environment.horizon_color.y > 16.0f ||
        environment.horizon_color.z < 0.0f || environment.horizon_color.z > 16.0f ||
        environment.zenith_color.x < 0.0f || environment.zenith_color.x > 16.0f ||
        environment.zenith_color.y < 0.0f || environment.zenith_color.y > 16.0f ||
        environment.zenith_color.z < 0.0f || environment.zenith_color.z > 16.0f ||
        environment.intensity < 0.0f || environment.intensity > 16.0f ||
        environment.hdr_rotation < -1000000.0f ||
        environment.hdr_rotation > 1000000.0f ||
        environment.mode < HENKA_SCENE_ENVIRONMENT_GRADIENT ||
        environment.mode > HENKA_SCENE_ENVIRONMENT_PROCEDURAL ||
        !henka_is_finite_float(environment.atmosphere.rayleigh_scattering) ||
        !henka_is_finite_float(environment.atmosphere.mie_scattering) ||
        !henka_is_finite_float(environment.atmosphere.mie_anisotropy) ||
        !henka_is_finite_float(environment.atmosphere.density) ||
        !henka_is_finite_float(environment.atmosphere.turbidity) ||
        !henka_is_finite_float(environment.atmosphere.ozone_absorption) ||
        !henka_is_finite_float(environment.atmosphere.atmosphere_height) ||
        !henka_is_finite_float(environment.atmosphere.planet_radius) ||
        !henka_scene_vec3_is_finite(environment.atmosphere.ground_albedo) ||
        !henka_is_finite_float(environment.atmosphere.horizon_intensity) ||
        environment.atmosphere.rayleigh_scattering < 0.0f ||
        environment.atmosphere.rayleigh_scattering > 8.0f ||
        environment.atmosphere.mie_scattering < 0.0f ||
        environment.atmosphere.mie_scattering > 8.0f ||
        environment.atmosphere.mie_anisotropy < -0.99f ||
        environment.atmosphere.mie_anisotropy > 0.99f ||
        environment.atmosphere.density < 0.0f ||
        environment.atmosphere.density > 8.0f ||
        environment.atmosphere.turbidity < 0.0f ||
        environment.atmosphere.turbidity > 32.0f ||
        environment.atmosphere.ozone_absorption < 0.0f ||
        environment.atmosphere.ozone_absorption > 8.0f ||
        environment.atmosphere.atmosphere_height <= 0.0f ||
        environment.atmosphere.atmosphere_height > 100000.0f ||
        environment.atmosphere.planet_radius <= 0.0f ||
        environment.atmosphere.planet_radius > 1000000000.0f ||
        environment.atmosphere.ground_albedo.x < 0.0f ||
        environment.atmosphere.ground_albedo.y < 0.0f ||
        environment.atmosphere.ground_albedo.z < 0.0f ||
        environment.atmosphere.ground_albedo.x > 16.0f ||
        environment.atmosphere.ground_albedo.y > 16.0f ||
        environment.atmosphere.ground_albedo.z > 16.0f ||
        environment.atmosphere.horizon_intensity < 0.0f ||
        environment.atmosphere.horizon_intensity > 16.0f ||
        !henka_is_finite_float(environment.time_of_day_hours) ||
        !henka_is_finite_float(environment.day_length_seconds) ||
        !henka_is_finite_float(environment.time_scale) ||
        environment.time_of_day_hours < 0.0f ||
        environment.time_of_day_hours >= 24.0f ||
        environment.day_length_seconds <= 0.0f ||
        environment.day_length_seconds > 604800.0f ||
        environment.time_scale < -64.0f ||
        environment.time_scale > 64.0f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if (environment.sun.enabled)
    {
        sun_direction_length = henka_vec3_length(environment.sun.direction);
        if (!henka_scene_vec3_is_finite(environment.sun.direction) ||
            !henka_scene_vec3_is_finite(environment.sun.color) ||
            !henka_is_finite_float(environment.sun.intensity) ||
            !henka_is_finite_float(environment.sun.angular_radius) ||
            sun_direction_length <= 0.000001f ||
            environment.sun.color.x < 0.0f || environment.sun.color.y < 0.0f || environment.sun.color.z < 0.0f ||
            environment.sun.color.x > 16.0f || environment.sun.color.y > 16.0f || environment.sun.color.z > 16.0f ||
            environment.sun.intensity < 0.0f || environment.sun.intensity > 64.0f ||
            environment.sun.angular_radius < 0.0001f || environment.sun.angular_radius > 0.5f)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }

    if (environment.moon.enabled)
    {
        sun_direction_length = henka_vec3_length(environment.moon.direction);
        if (!henka_scene_vec3_is_finite(environment.moon.direction) ||
            !henka_scene_vec3_is_finite(environment.moon.color) ||
            !henka_is_finite_float(environment.moon.intensity) ||
            !henka_is_finite_float(environment.moon.angular_radius) ||
            sun_direction_length <= 0.000001f ||
            environment.moon.color.x < 0.0f || environment.moon.color.y < 0.0f || environment.moon.color.z < 0.0f ||
            environment.moon.color.x > 16.0f || environment.moon.color.y > 16.0f || environment.moon.color.z > 16.0f ||
            environment.moon.intensity < 0.0f || environment.moon.intensity > 16.0f ||
            environment.moon.angular_radius < 0.0001f || environment.moon.angular_radius > 0.5f)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    if (!henka_is_finite_float(environment.stars.intensity) ||
        !henka_is_finite_float(environment.stars.rotation) ||
        environment.stars.intensity < 0.0f || environment.stars.intensity > 16.0f ||
        environment.stars.rotation < -1000000.0f || environment.stars.rotation > 1000000.0f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!henka_scene_render_revision_available(scene))
    {
        return HENKA_ERROR_LIMIT;
    }

    if (scene->environment.time_of_day_hours != environment.time_of_day_hours)
        scene->day_carry = 0.0;
    henka_scene_rebase_clouds(scene, environment.clouds.offset);
    scene->environment = environment;
    if (environment.sun.enabled)
    {
        const henka_vec3 direction =
            henka_scene_environment_evaluate_sun_direction(&environment);
        const float elevation = -direction.y;
        scene->light_direction = direction;
        scene->light_color = environment.sun.color;
        scene->light_intensity = environment.sun.intensity *
            (environment.sun.manual_direction ? 1.0f : fmaxf(elevation, 0.0f));
    }
    if (scene->environment.moon.enabled && !scene->environment.moon.manual_direction)
    {
        scene->environment.moon.direction = scene->environment.sun.enabled ?
            henka_vec3_scale(scene->light_direction, -1.0f) :
            henka_vec3_normalize(environment.moon.direction);
    }
    henka_scene_bump_render_revision(scene);
    return HENKA_SUCCESS;
}

henka_result henka_scene_set_environment_preset(
    henka_scene* scene,
    henka_scene_environment_preset preset)
{
    henka_scene_environment_desc environment;
    henka_scene_environment_desc current;

    if (scene == NULL || preset < HENKA_SCENE_ENVIRONMENT_PRESET_CLEAR_MIDDAY ||
        preset >= HENKA_SCENE_ENVIRONMENT_PRESET_COUNT)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    environment = henka_scene_environment_default();
    if (henka_scene_get_environment(scene, &current) == HENKA_SUCCESS)
    {
        /* The preset changes environment presentation but does not take
         * ownership of or discard the existing manager-owned source. */
        environment.hdr_texture = current.hdr_texture;
    }
    environment.mode = HENKA_SCENE_ENVIRONMENT_PROCEDURAL;
    environment.sun.manual_direction = false;
    switch (preset)
    {
        case HENKA_SCENE_ENVIRONMENT_PRESET_GOLDEN_HOUR:
            environment.ground_color = (henka_vec3){0.12f, 0.055f, 0.025f};
            environment.horizon_color = (henka_vec3){0.72f, 0.26f, 0.08f};
            environment.zenith_color = (henka_vec3){0.10f, 0.13f, 0.28f};
            environment.intensity = 1.25f;
            environment.atmosphere.mie_scattering = 0.14f;
            environment.atmosphere.turbidity = 3.5f;
            environment.sun.color = (henka_vec3){1.0f, 0.68f, 0.42f};
            environment.sun.intensity = 2.0f;
            environment.moon.enabled = false;
            environment.stars.enabled = false;
            environment.time_of_day_hours = 17.5f;
            break;
        case HENKA_SCENE_ENVIRONMENT_PRESET_MOONLIT_NIGHT:
            environment.ground_color = (henka_vec3){0.006f, 0.009f, 0.022f};
            environment.horizon_color = (henka_vec3){0.035f, 0.055f, 0.12f};
            environment.zenith_color = (henka_vec3){0.004f, 0.008f, 0.025f};
            environment.intensity = 0.55f;
            environment.sun.intensity = 0.15f;
            environment.moon.intensity = 0.35f;
            environment.stars.intensity = 0.35f;
            environment.time_of_day_hours = 0.5f;
            break;
        case HENKA_SCENE_ENVIRONMENT_PRESET_ALIEN_HAZE:
            environment.ground_color = (henka_vec3){0.035f, 0.008f, 0.06f};
            environment.horizon_color = (henka_vec3){0.34f, 0.05f, 0.24f};
            environment.zenith_color = (henka_vec3){0.02f, 0.08f, 0.16f};
            environment.intensity = 1.4f;
            environment.atmosphere.rayleigh_scattering = 0.55f;
            environment.atmosphere.mie_scattering = 0.22f;
            environment.atmosphere.mie_anisotropy = -0.35f;
            environment.atmosphere.turbidity = 7.0f;
            environment.atmosphere.ground_albedo = (henka_vec3){0.16f, 0.04f, 0.22f};
            environment.sun.manual_direction = true;
            environment.sun.direction = (henka_vec3){-0.25f, -0.82f, 0.52f};
            environment.sun.color = (henka_vec3){0.46f, 0.72f, 1.0f};
            environment.sun.intensity = 2.4f;
            environment.moon.enabled = true;
            environment.moon.color = (henka_vec3){1.0f, 0.30f, 0.72f};
            environment.moon.intensity = 0.22f;
            environment.moon.angular_radius = 0.012f;
            environment.stars.intensity = 0.20f;
            environment.time_of_day_hours = 20.0f;
            break;
        case HENKA_SCENE_ENVIRONMENT_PRESET_CLEAR_MIDDAY:
        case HENKA_SCENE_ENVIRONMENT_PRESET_COUNT:
        default:
            environment.time_of_day_hours = 12.0f;
            break;
    }
    environment.time_of_day_enabled = false;
    return henka_scene_set_environment(scene, environment);
}

static float henka_scene_weather_mix(float a, float b, float factor)
{
    return (float)((1.0 - (double)factor) * (double)a + (double)factor * (double)b);
}

static float henka_scene_weather_mix_phase(float a, float b, float factor)
{
    double delta = (double)b - (double)a;
    if (delta > 128.0)
        delta -= 256.0;
    else if (delta < -128.0)
        delta += 256.0;
    return henka_scene_wrap_environment_phase((double)a + delta * (double)factor, 256.0);
}

static henka_scene_cloud_desc henka_scene_mix_clouds(
    henka_scene_cloud_desc a,henka_scene_cloud_desc b,float factor)
{
    bool enabled_a=a.enabled,enabled_b=b.enabled;
    if (factor==0.0f) return a;
    if (factor==1.0f) return b;
    if (henka_scene_cloud_is_empty(&a) && henka_scene_cloud_is_empty(&b)) return a;
    if (henka_scene_cloud_is_empty(&a)) a=b;
    if (henka_scene_cloud_is_empty(&b)) b=a;
    if (!enabled_a) a.density=0.0f;
    if (!enabled_b) b.density=0.0f;
    return (henka_scene_cloud_desc){
        enabled_a || enabled_b,
        henka_scene_weather_mix(a.coverage,b.coverage,factor),
        henka_scene_weather_mix(a.density,b.density,factor),
        henka_scene_weather_mix(a.base_height,b.base_height,factor),
        henka_scene_weather_mix(a.thickness,b.thickness,factor),
        henka_scene_weather_mix(a.horizontal_scale,b.horizontal_scale,factor),
        {henka_scene_weather_mix(a.wind.x,b.wind.x,factor),
         henka_scene_weather_mix(a.wind.y,b.wind.y,factor)},
        {henka_scene_weather_mix_phase(a.offset.x,b.offset.x,factor),
         henka_scene_weather_mix_phase(a.offset.y,b.offset.y,factor)},
        henka_scene_weather_mix(a.shadow_strength,b.shadow_strength,factor)};
}
static bool henka_scene_weather_cloud_valid(const henka_scene_cloud_desc* cloud,float aerial)
{
    return henka_scene_cloud_validate(cloud) && isfinite(aerial) && aerial>=0.0f && aerial<=0.1f;
}
henka_result henka_scene_blend_weather(
    henka_scene* scene,
    const henka_scene_environment_desc* from,
    const henka_scene_environment_desc* to,
    float factor)
{
    henka_scene_environment_desc candidate;
    if (scene==NULL || from==NULL || to==NULL || !isfinite(factor) ||
        factor<0.0f || factor>1.0f ||
        !henka_scene_weather_cloud_valid(&from->clouds,from->aerial_perspective_density) ||
        !henka_scene_weather_cloud_valid(&to->clouds,to->aerial_perspective_density))
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (scene->environment.mode!=HENKA_SCENE_ENVIRONMENT_PROCEDURAL)
        return HENKA_ERROR_INVALID_STATE;
    candidate=scene->environment;
    candidate.clouds=henka_scene_mix_clouds(from->clouds,to->clouds,factor);
    candidate.aerial_perspective_density=henka_scene_weather_mix(
        from->aerial_perspective_density,to->aerial_perspective_density,factor);
    return henka_scene_set_environment(scene,candidate);
}

henka_result henka_scene_get_environment(
    const henka_scene* scene,
    henka_scene_environment_desc* out_environment)
{
    if (scene == NULL || out_environment == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    *out_environment = scene->environment;
    return HENKA_SUCCESS;
}

/* Keep only the rounding error, including across a wrap to zero.
 * Callers stage the carry until the scene accepts the visible update. */
static float henka_scene_advance_phase(float phase, double delta, double period, double* carry)
{
    double wrapped = fmod(((double)phase + *carry) + delta, period);
    if (wrapped < 0.0) wrapped += period;
    const float rounded = (float)wrapped;
    *carry = wrapped - (double)rounded;
    return rounded >= (float)period ? 0.0f : rounded;
}

henka_result henka_scene_advance_environment_time(
    henka_scene* scene,
    float delta_seconds)
{
    henka_scene_environment_desc environment;
    double scaled_seconds;

    if (scene == NULL || !henka_is_finite_float(delta_seconds) ||
        delta_seconds < -86400.0f || delta_seconds > 86400.0f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    environment = scene->environment;
    if (!environment.time_of_day_enabled)
    {
        return HENKA_SUCCESS;
    }
    scaled_seconds = (double)delta_seconds * (double)environment.time_scale;
    if (scaled_seconds == 0.0)
        return HENKA_SUCCESS;
    double day = scene->day_carry;
    double x = scene->cloud_carry[0], y = scene->cloud_carry[1];
    environment.time_of_day_hours = henka_scene_advance_phase(environment.time_of_day_hours,
        scaled_seconds / (double)environment.day_length_seconds * 24.0, 24.0, &day);
    if (environment.clouds.enabled)
    {
        environment.clouds.offset.x = henka_scene_advance_phase(environment.clouds.offset.x,
            scaled_seconds * environment.clouds.wind.x / environment.clouds.horizontal_scale, 256.0, &x);
        environment.clouds.offset.y = henka_scene_advance_phase(environment.clouds.offset.y,
            scaled_seconds * environment.clouds.wind.y / environment.clouds.horizontal_scale, 256.0, &y);
    }
    const henka_result result = henka_scene_set_environment(scene, environment);
    if (result == HENKA_SUCCESS)
    {
        scene->day_carry = day;
        scene->cloud_carry[0] = x;
        scene->cloud_carry[1] = y;
    }
    return result;
}

static bool henka_scene_precipitation_unit(float value)
{
    return isfinite(value) && value >= 0.0f && value <= 1.0f;
}

static bool henka_scene_precipitation_offset(henka_vec3 offset)
{
    return isfinite(offset.x) && offset.x >= 0.0f && offset.x < 256.0f &&
        isfinite(offset.y) && offset.y >= 0.0f && offset.y < 256.0f &&
        isfinite(offset.z) && offset.z >= 0.0f && offset.z < 256.0f;
}

bool henka_scene_precipitation_is_valid(const henka_scene_precipitation_desc* value)
{
    return value!=NULL && henka_scene_precipitation_unit(value->rain) &&
        henka_scene_precipitation_unit(value->snow) &&
        henka_scene_precipitation_unit(value->storm_strength) &&
        isfinite(value->wind.x) && fabsf(value->wind.x) <= 100.0f &&
        isfinite(value->wind.y) && fabsf(value->wind.y) <= 100.0f &&
        henka_scene_precipitation_offset(value->rain_offset) &&
        henka_scene_precipitation_offset(value->snow_offset) &&
        isfinite(value->storm_phase) && value->storm_phase >= 0.0f &&
        value->storm_phase < 16.0f;
}

static bool henka_scene_precipitation_equal(const henka_scene_precipitation_desc* p,
    const henka_scene_precipitation_desc* q)
{
    return p->rain==q->rain && p->snow==q->snow && p->wind.x==q->wind.x && p->wind.y==q->wind.y &&
        p->rain_offset.x==q->rain_offset.x && p->rain_offset.y==q->rain_offset.y &&
        p->rain_offset.z==q->rain_offset.z && p->snow_offset.x==q->snow_offset.x &&
        p->snow_offset.y==q->snow_offset.y && p->snow_offset.z==q->snow_offset.z &&
        p->storm_strength==q->storm_strength && p->storm_phase==q->storm_phase;
}

static void henka_scene_rebase_offset(henka_vec3 before, henka_vec3 after, double carry[3])
{
    if (before.x != after.x) carry[0] = 0.0;
    if (before.y != after.y) carry[1] = 0.0;
    if (before.z != after.z) carry[2] = 0.0;
}

static void henka_scene_rebase_precipitation(henka_scene* scene, const henka_scene_precipitation_desc* next)
{
    const henka_scene_precipitation_desc* old = &scene->precipitation;
    henka_scene_rebase_offset(old->rain_offset, next->rain_offset, scene->precipitation_carry.rain);
    henka_scene_rebase_offset(old->snow_offset, next->snow_offset, scene->precipitation_carry.snow);
    if (old->storm_phase != next->storm_phase) scene->precipitation_carry.storm = 0.0;
}

henka_result henka_scene_set_precipitation(
    henka_scene* scene, henka_scene_precipitation_desc precipitation)
{
    if (scene == NULL || !henka_scene_precipitation_is_valid(&precipitation))
        return HENKA_ERROR_INVALID_ARGUMENT;
    if(henka_scene_precipitation_equal(&scene->precipitation,&precipitation)) return HENKA_SUCCESS;
    if (!henka_scene_render_revision_available(scene))
        return HENKA_ERROR_LIMIT;
    henka_scene_rebase_precipitation(scene, &precipitation);
    scene->precipitation = precipitation;
    henka_scene_bump_render_revision(scene);
    return HENKA_SUCCESS;
}

henka_result henka_scene_get_precipitation(
    const henka_scene* scene, henka_scene_precipitation_desc* out_precipitation)
{
    if (scene == NULL || out_precipitation == NULL)
        return HENKA_ERROR_INVALID_ARGUMENT;
    *out_precipitation = scene->precipitation;
    return HENKA_SUCCESS;
}

static henka_vec3 henka_scene_precipitation_advance_offset(
    henka_vec3 offset, henka_vec2 wind, double seconds, double fall_speed, double carry[3])
{
    return (henka_vec3){
        henka_scene_advance_phase(offset.x, seconds * (double)wind.x, 256.0, &carry[0]),
        henka_scene_advance_phase(offset.y, -seconds * fall_speed, 256.0, &carry[1]),
        henka_scene_advance_phase(offset.z, seconds * (double)wind.y, 256.0, &carry[2])};
}

henka_result henka_scene_advance_precipitation(
    henka_scene* scene, float delta_seconds)
{
    henka_scene_precipitation_desc candidate;
    if (scene == NULL || !isfinite(delta_seconds) ||
        delta_seconds < -86400.0f || delta_seconds > 86400.0f)
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_precipitation_carry carry = scene->precipitation_carry;
    candidate = scene->precipitation;
    if (delta_seconds == 0.0f ||
        (candidate.rain == 0.0f && candidate.snow == 0.0f && candidate.storm_strength == 0.0f))
        return HENKA_SUCCESS;
    if (candidate.rain > 0.0f)
        candidate.rain_offset = henka_scene_precipitation_advance_offset(
            candidate.rain_offset, candidate.wind, (double)delta_seconds, HENKA_PRECIPITATION_RAIN_FALL_SPEED, carry.rain);
    if (candidate.snow > 0.0f)
        candidate.snow_offset = henka_scene_precipitation_advance_offset(
            candidate.snow_offset, candidate.wind, (double)delta_seconds, HENKA_PRECIPITATION_SNOW_FALL_SPEED, carry.snow);
    if (candidate.storm_strength > 0.0f)
        candidate.storm_phase = henka_scene_advance_phase(
            candidate.storm_phase, delta_seconds, 16.0, &carry.storm);
    /* Advancing rain/snow offsets and flash phase affects presentation only.
     * Keep the general render revision contract but do not invalidate the
     * weather-free surface history or selection just for moving droplets.
     * Explicit authored weather edits retain the full content revision. */
    if (!henka_scene_precipitation_is_valid(&candidate))
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (!henka_scene_precipitation_equal(&scene->precipitation, &candidate))
    {
        if (!henka_scene_bump_camera_revision(scene))
            return HENKA_ERROR_LIMIT;
        scene->precipitation = candidate;
    }
    scene->precipitation_carry = carry;
    return HENKA_SUCCESS;
}


static bool henka_scene_weather_state_valid(const henka_scene_weather_state* state)
{
    return state!=NULL &&
        henka_scene_weather_cloud_valid(&state->clouds,state->aerial_perspective_density) &&
        henka_scene_precipitation_is_valid(&state->precipitation);
}
static henka_vec3 henka_scene_weather_offset_mix(henka_vec3 a,henka_vec3 b,float factor)
{
    return (henka_vec3){henka_scene_weather_mix_phase(a.x,b.x,factor),
        henka_scene_weather_mix_phase(a.y,b.y,factor),
        henka_scene_weather_mix_phase(a.z,b.z,factor)};
}
static float henka_scene_weather_storm_mix(float a,float b,float factor)
{
    double delta=(double)b-a;
    if (delta>8.0) delta-=16.0;
    else if (delta<-8.0) delta+=16.0;
    return henka_scene_wrap_environment_phase((double)a+delta*factor,16.0);
}
static henka_scene_weather_state henka_scene_weather_interpolate(
    const henka_scene_weather_state* a,const henka_scene_weather_state* b,float factor)
{
    henka_scene_weather_state result={0};
    if (factor==0.0f) return *a;
    if (factor==1.0f) return *b;
    result.clouds=henka_scene_mix_clouds(a->clouds,b->clouds,factor);
    result.aerial_perspective_density=henka_scene_weather_mix(
        a->aerial_perspective_density,b->aerial_perspective_density,factor);
    result.precipitation.rain=henka_scene_weather_mix(a->precipitation.rain,b->precipitation.rain,factor);
    result.precipitation.snow=henka_scene_weather_mix(a->precipitation.snow,b->precipitation.snow,factor);
    result.precipitation.wind=(henka_vec2){
        henka_scene_weather_mix(a->precipitation.wind.x,b->precipitation.wind.x,factor),
        henka_scene_weather_mix(a->precipitation.wind.y,b->precipitation.wind.y,factor)};
    result.precipitation.rain_offset=henka_scene_weather_offset_mix(
        a->precipitation.rain_offset,b->precipitation.rain_offset,factor);
    result.precipitation.snow_offset=henka_scene_weather_offset_mix(
        a->precipitation.snow_offset,b->precipitation.snow_offset,factor);
    result.precipitation.storm_strength=henka_scene_weather_mix(
        a->precipitation.storm_strength,b->precipitation.storm_strength,factor);
    result.precipitation.storm_phase=henka_scene_weather_storm_mix(
        a->precipitation.storm_phase,b->precipitation.storm_phase,factor);
    return result;
}
henka_result henka_scene_weather_sample(const henka_scene_weather_key* keys,
    size_t count,uint64_t loop_period,uint64_t tick,henka_scene_weather_state* out)
{
    size_t lo=0U,hi=count;
    uint64_t right_tick;
    const henka_scene_weather_key* left;
    const henka_scene_weather_key* right;
    double fraction;
    henka_scene_weather_state result;
    if (keys==NULL || out==NULL || count==0U || count>HENKA_SCENE_MAX_WEATHER_KEYS ||
        keys[0].tick!=0U || (loop_period && loop_period<=keys[count-1U].tick))
        return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0U;i<count;++i)
        if (!henka_scene_weather_state_valid(&keys[i].state) ||
            keys[i].curve<HENKA_SCENE_WEATHER_HOLD || keys[i].curve>HENKA_SCENE_WEATHER_SMOOTH ||
            (i && keys[i-1U].tick>=keys[i].tick)) return HENKA_ERROR_INVALID_ARGUMENT;
    if (loop_period) tick%=loop_period;
    /* Upper bound identifies the outgoing segment, with exact authored
     * keys and the clamped last sample handled without float arithmetic. */
    while (lo<hi)
    {
        size_t mid=lo+(hi-lo)/2U;
        if (keys[mid].tick<=tick) lo=mid+1U;
        else hi=mid;
    }
    left=&keys[lo-1U];
    if (tick==left->tick || left->curve==HENKA_SCENE_WEATHER_HOLD ||
        (lo==count && !loop_period) || count==1U)
    { *out=left->state; return HENKA_SUCCESS; }
    right=lo<count ? &keys[lo] : &keys[0];
    right_tick=lo<count ? right->tick : loop_period;
    /* Evaluate from the nearer endpoint so the final interior ticks
     * never round up to a completed fade. Smoothstep is symmetric. */
    const uint64_t elapsed=tick-left->tick, remaining=right_tick-tick;
    const bool reverse=remaining<elapsed;
    fraction=(double)(reverse?remaining:elapsed)/(double)(right_tick-left->tick);
    if (left->curve==HENKA_SCENE_WEATHER_SMOOTH)
        fraction=fraction*fraction*(3.0-2.0*fraction);
    result=reverse ? henka_scene_weather_interpolate(&right->state,&left->state,(float)fraction) :
        henka_scene_weather_interpolate(&left->state,&right->state,(float)fraction);
    if (!henka_scene_weather_state_valid(&result)) return HENKA_ERROR_NUMERIC_RANGE;
    *out=result; return HENKA_SUCCESS;
}
static bool henka_scene_weather_equal(const henka_scene_weather_state* a,const henka_scene_weather_state* b)
{
    const henka_scene_cloud_desc* x=&a->clouds,*y=&b->clouds;
    const henka_scene_precipitation_desc* p=&a->precipitation,*q=&b->precipitation;
    return a->aerial_perspective_density==b->aerial_perspective_density &&
        x->enabled==y->enabled && x->coverage==y->coverage && x->density==y->density &&
        x->base_height==y->base_height && x->thickness==y->thickness && x->horizontal_scale==y->horizontal_scale &&
        x->wind.x==y->wind.x && x->wind.y==y->wind.y && x->offset.x==y->offset.x &&
        x->offset.y==y->offset.y && x->shadow_strength==y->shadow_strength &&
        henka_scene_precipitation_equal(p,q);
}
henka_result henka_scene_get_weather(const henka_scene* scene,henka_scene_weather_state* out)
{
    if (scene==NULL || scene->destroyed || out==NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    *out=(henka_scene_weather_state){scene->environment.clouds,
        scene->environment.aerial_perspective_density,scene->precipitation};
    return HENKA_SUCCESS;
}
henka_result henka_scene_apply_weather(henka_scene* scene,const henka_scene_weather_state* weather)
{
    henka_scene_weather_state current;
    if (!henka_scene_weather_state_valid(weather) ||
        henka_scene_get_weather(scene,&current)!=HENKA_SUCCESS)
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (scene->environment.mode!=HENKA_SCENE_ENVIRONMENT_PROCEDURAL)
        return HENKA_ERROR_INVALID_STATE;
    if (henka_scene_weather_equal(&current,weather)) return HENKA_SUCCESS;
    if (!henka_scene_render_revision_available(scene)) return HENKA_ERROR_LIMIT;
    /* All changed fields have already passed the same domain validators
     * as the individual setters. No solar or derived light state changes. */
    henka_scene_rebase_clouds(scene, weather->clouds.offset);
    henka_scene_rebase_precipitation(scene, &weather->precipitation);
    scene->environment.clouds=weather->clouds;
    scene->environment.aerial_perspective_density=weather->aerial_perspective_density;
    scene->precipitation=weather->precipitation;
    (void)henka_scene_bump_render_revision(scene);
    return HENKA_SUCCESS;
}
henka_result henka_scene_apply_weather_track(henka_scene* scene,const henka_scene_weather_key* keys,
    size_t count,uint64_t loop_period,uint64_t tick)
{
    henka_scene_weather_state sample;
    henka_result result=henka_scene_weather_sample(keys,count,loop_period,tick,&sample);
    return result==HENKA_SUCCESS ? henka_scene_apply_weather(scene,&sample) : result;
}

static henka_result henka_scene_validate_reflection_probe(
    const henka_scene_reflection_probe_desc* probe)
{
    if (probe == NULL ||
        !henka_scene_vec3_is_finite(probe->position) ||
        !henka_scene_vec3_is_finite(probe->extents) ||
        !henka_is_finite_float(probe->influence) ||
        probe->extents.x <= 0.0f || probe->extents.y <= 0.0f || probe->extents.z <= 0.0f ||
        probe->extents.x > 65536.0f || probe->extents.y > 65536.0f || probe->extents.z > 65536.0f ||
        probe->influence < 0.0f || probe->influence > 1000000.0f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return HENKA_SUCCESS;
}

henka_result henka_scene_add_reflection_probe(
    henka_scene* scene,
    henka_scene_reflection_probe_desc probe,
    uint32_t* out_probe_index)
{
    uint32_t index;

    if (out_probe_index != NULL)
    {
        *out_probe_index = UINT32_MAX;
    }
    if (scene == NULL || out_probe_index == NULL ||
        henka_scene_validate_reflection_probe(&probe) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!henka_scene_render_revision_available(scene))
    {
        return HENKA_ERROR_LIMIT;
    }
    for (index = 0U; index < HENKA_SCENE_MAX_REFLECTION_PROBES; ++index)
    {
        if (!scene->reflection_probe_active[index])
        {
            scene->reflection_probes[index] = probe;
            scene->reflection_probe_active[index] = true;
            *out_probe_index = index;
            henka_scene_bump_render_revision(scene);
            return HENKA_SUCCESS;
        }
    }
    return HENKA_ERROR_LIMIT;
}

henka_result henka_scene_update_reflection_probe(
    henka_scene* scene,
    uint32_t probe_index,
    henka_scene_reflection_probe_desc probe)
{
    if (scene == NULL || probe_index >= HENKA_SCENE_MAX_REFLECTION_PROBES ||
        !scene->reflection_probe_active[probe_index] ||
        henka_scene_validate_reflection_probe(&probe) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!henka_scene_render_revision_available(scene))
    {
        return HENKA_ERROR_LIMIT;
    }
    scene->reflection_probes[probe_index] = probe;
    henka_scene_bump_render_revision(scene);
    return HENKA_SUCCESS;
}

henka_result henka_scene_remove_reflection_probe(
    henka_scene* scene,
    uint32_t probe_index)
{
    if (scene == NULL || probe_index >= HENKA_SCENE_MAX_REFLECTION_PROBES ||
        !scene->reflection_probe_active[probe_index])
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!henka_scene_render_revision_available(scene))
    {
        return HENKA_ERROR_LIMIT;
    }
    memset(&scene->reflection_probes[probe_index], 0, sizeof(scene->reflection_probes[probe_index]));
    scene->reflection_probe_active[probe_index] = false;
    henka_scene_bump_render_revision(scene);
    return HENKA_SUCCESS;
}

henka_result henka_scene_get_reflection_probe(
    const henka_scene* scene,
    uint32_t probe_index,
    henka_scene_reflection_probe_desc* out_probe)
{
    if (scene == NULL || out_probe == NULL ||
        probe_index >= HENKA_SCENE_MAX_REFLECTION_PROBES ||
        !scene->reflection_probe_active[probe_index])
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_probe = scene->reflection_probes[probe_index];
    return HENKA_SUCCESS;
}

static henka_result henka_scene_validate_lod(const henka_scene_lod_desc* lod)
{
    uint32_t index;
    float previous_distance = 0.0f;

    if (lod == NULL || lod->level_count > HENKA_SCENE_MAX_LOD_LEVELS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (lod->level_count == 0U)
    {
        return HENKA_SUCCESS;
    }
    for (index = 0U; index < lod->level_count; ++index)
    {
        if (lod->meshes[index] == NULL ||
            !henka_is_finite_float(lod->max_distances[index]) ||
            lod->max_distances[index] <= previous_distance ||
            lod->max_distances[index] > 65536.0f)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        previous_distance = lod->max_distances[index];
    }
    return HENKA_SUCCESS;
}

henka_result henka_scene_set_entity_lod(
    henka_scene* scene,
    henka_entity entity,
    henka_scene_lod_desc lod)
{
    henka_scene_entity_record* record;

    if (scene == NULL || henka_scene_validate_lod(&lod) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    record = henka_scene_get_entity_record(scene, entity);
    if (record == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!henka_scene_render_revision_available(scene))
    {
        return HENKA_ERROR_LIMIT;
    }
    record->lod = lod;
    henka_scene_bump_render_revision(scene);
    return HENKA_SUCCESS;
}

henka_result henka_scene_get_entity_lod(
    const henka_scene* scene,
    henka_entity entity,
    henka_scene_lod_desc* out_lod)
{
    const henka_scene_entity_record* record;

    if (scene == NULL || out_lod == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    record = henka_scene_get_entity_record_const(scene, entity);
    if (record == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_lod = record->lod;
    return HENKA_SUCCESS;
}

henka_result henka_scene_validate_light(henka_scene_light_desc* light)
{
    henka_vec3 direction;

    if (light == NULL || light->type < HENKA_SCENE_LIGHT_POINT ||
        light->type > HENKA_SCENE_LIGHT_SPOT ||
        !henka_scene_vec3_is_finite(light->position) ||
        !henka_scene_vec3_is_finite(light->direction) ||
        !henka_scene_vec3_is_finite(light->color) ||
        !henka_is_finite_float(light->intensity) ||
        !henka_is_finite_float(light->range) ||
        !henka_is_finite_float(light->inner_cone_cosine) ||
        !henka_is_finite_float(light->outer_cone_cosine) ||
        light->intensity < 0.0f || light->intensity > 100000.0f ||
        light->range <= 0.0f || light->range > 100000.0f ||
        light->color.x < 0.0f || light->color.y < 0.0f || light->color.z < 0.0f ||
        light->color.x > 16.0f || light->color.y > 16.0f || light->color.z > 16.0f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (henka_vec3_length(light->direction) <= 0.000001f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    direction = henka_vec3_normalize(light->direction);
    light->direction = direction;
    if (light->type == HENKA_SCENE_LIGHT_SPOT &&
        (light->inner_cone_cosine < 0.0f || light->inner_cone_cosine > 1.0f ||
         light->outer_cone_cosine < 0.0f || light->outer_cone_cosine > 1.0f ||
         light->inner_cone_cosine < light->outer_cone_cosine))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (light->upper_cutoff.enabled)
    {
        const henka_scene_spot_cutoff* c=&light->upper_cutoff;
        const float up_length=henka_vec3_length(c->up);
        const float orthogonal=henka_vec3_dot(c->up,light->direction);
        /* A canonical optical frame is part of the descriptor. Do not
         * normalize it again on load or pose replay, preserving exact bits. */
        if(light->type!=HENKA_SCENE_LIGHT_SPOT ||
            !isfinite(up_length) || fabsf(up_length-1.0f)>16.0f*FLT_EPSILON ||
            !isfinite(orthogonal) || fabsf(orthogonal)>16.0f*FLT_EPSILON ||
            !isfinite(c->fade_start_radians) || !isfinite(c->fade_end_radians) ||
            c->fade_start_radians<=-HENKA_PI*0.5f || c->fade_end_radians>=HENKA_PI*0.5f ||
            c->fade_start_radians>=c->fade_end_radians ||
            !(tanf(c->fade_start_radians)<tanf(c->fade_end_radians)))
            return HENKA_ERROR_INVALID_ARGUMENT;
    }
    else
    {
        light->upper_cutoff=(henka_scene_spot_cutoff){0};
    }
    return HENKA_SUCCESS;
}

henka_result henka_scene_get_extended_lights(const henka_scene* scene,
    const henka_scene_light_entry** out_entries,size_t* out_count)
{
    if(out_entries)*out_entries=NULL;
    if(out_count)*out_count=0;
    if(!scene||scene->destroyed||!out_entries||!out_count)return HENKA_ERROR_INVALID_ARGUMENT;
    *out_entries=scene->extended_lights.entries;*out_count=scene->extended_lights.count;return HENKA_SUCCESS;
}
henka_result henka_scene_set_extended_lights(henka_scene* scene,
    const henka_scene_light_entry* entries,size_t count)
{
    if(!scene||scene->destroyed)return HENKA_ERROR_INVALID_ARGUMENT;
    if(!henka_scene_render_revision_available(scene))return HENKA_ERROR_LIMIT;
    if(henka_local_light_extension_equal(&scene->extended_lights,entries,count))return HENKA_SUCCESS;
    henka_result r=henka_local_light_replace(&scene->extended_lights,entries,count);
    if(r==HENKA_SUCCESS)henka_scene_bump_render_revision(scene);
    return r;
}
size_t henka_scene_get_light_count(const henka_scene* scene)
{
    if(!scene||scene->destroyed)return 0;
    size_t count=scene->extended_lights.count;
    for(size_t i=0;i<HENKA_SCENE_MAX_LOCAL_LIGHTS;++i)count+=scene->local_light_active[i]?1U:0U;
    return count;
}
henka_result henka_scene_add_light(henka_scene* scene,henka_scene_light_desc light,uint32_t* out_index)
{
    if(out_index)*out_index=UINT32_MAX;
    if(!scene||scene->destroyed||!out_index||henka_scene_validate_light(&light)!=HENKA_SUCCESS)return HENKA_ERROR_INVALID_ARGUMENT;
    if(!henka_scene_render_revision_available(scene))return HENKA_ERROR_LIMIT;
    for(uint32_t i=0;i<HENKA_SCENE_MAX_LOCAL_LIGHTS;++i)if(!scene->local_light_active[i]){
        scene->local_lights[i]=light;scene->local_light_active[i]=true;*out_index=i;henka_scene_bump_render_revision(scene);return HENKA_SUCCESS;
    }
    uint32_t id=henka_local_light_next(&scene->extended_lights);
    if(id==UINT32_MAX)return HENKA_ERROR_LIMIT;
    henka_result r=henka_local_light_insert(&scene->extended_lights,id,light);
    if(r==HENKA_SUCCESS){*out_index=id;henka_scene_bump_render_revision(scene);}return r;
}
henka_result henka_scene_update_light(henka_scene* scene,uint32_t index,henka_scene_light_desc light)
{
    if(!scene||scene->destroyed||henka_scene_validate_light(&light)!=HENKA_SUCCESS)return HENKA_ERROR_INVALID_ARGUMENT;
    henka_scene_light_desc existing;
    if(henka_scene_get_light(scene,index,&existing)!=HENKA_SUCCESS)return HENKA_ERROR_INVALID_ARGUMENT;
    if(!henka_scene_render_revision_available(scene))return HENKA_ERROR_LIMIT;
    henka_result r=HENKA_SUCCESS;
    if(index<HENKA_SCENE_MAX_LOCAL_LIGHTS)scene->local_lights[index]=light;
    else r=henka_local_light_update(&scene->extended_lights,index,light);
    if(r==HENKA_SUCCESS)henka_scene_bump_render_revision(scene);
    return r;
}

static henka_result henka_scene_prepare_light_pose_updates(const henka_scene* scene,
    const henka_scene_light_pose_update* updates,size_t count,bool* changed)
{
    if(!scene || scene->destroyed || (count && !updates) ||
        count>SIZE_MAX/sizeof(*updates))return HENKA_ERROR_INVALID_ARGUMENT;
    *changed=false;
    for(size_t i=0U;i<count;++i)
    {
        const henka_scene_light_pose_update* update=&updates[i];
        if(i && updates[i-1U].index>=update->index)return HENKA_ERROR_INVALID_ARGUMENT;
        henka_scene_light_desc current={0};
        if(henka_scene_get_light(scene,update->index,&current)!=HENKA_SUCCESS ||
            !henka_local_light_desc_equal(&current,&update->expected))return HENKA_ERROR_INVALID_STATE;
        henka_scene_light_desc candidate=current;
        candidate.position=update->position;candidate.direction=update->direction;
        if(candidate.upper_cutoff.enabled)
            candidate.upper_cutoff.up=update->upper_cutoff_up;
        else if(update->upper_cutoff_up.x!=0.0f||update->upper_cutoff_up.y!=0.0f||
            update->upper_cutoff_up.z!=0.0f)return HENKA_ERROR_INVALID_ARGUMENT;
        const float length=henka_vec3_length(candidate.direction);
        if(!isfinite(length) || fabsf(length-1.0f)>4.0f*FLT_EPSILON)
            return HENKA_ERROR_INVALID_ARGUMENT;
        /* Existing validation is authoritative. Keep the caller's already
         * canonical direction bits, including an exact saved snapshot. */
        henka_scene_light_desc validated=candidate;
        if(henka_scene_validate_light(&validated)!=HENKA_SUCCESS)return HENKA_ERROR_INVALID_ARGUMENT;
        if(!henka_local_light_desc_equal(&current,&candidate))*changed=true;
    }
    return *changed && !henka_scene_render_revision_available(scene)?HENKA_ERROR_LIMIT:HENKA_SUCCESS;
}
henka_result henka_scene_validate_light_pose_updates(const henka_scene* scene,
    const henka_scene_light_pose_update* updates,size_t count)
{
    bool changed=false;
    return henka_scene_prepare_light_pose_updates(scene,updates,count,&changed);
}
henka_result henka_scene_update_light_poses(henka_scene* scene,
    const henka_scene_light_pose_update* updates,size_t count)
{
    bool changed=false;
    const henka_result result=henka_scene_prepare_light_pose_updates(scene,updates,count,&changed);
    if(result!=HENKA_SUCCESS || !changed)return result;
    /* All entries and identities were preflighted. No allocation, topology
     * change, normalization or fallible operation between publications. */
    for(size_t i=0U;i<count;++i)
    {
        const henka_scene_light_pose_update* update=&updates[i];
        henka_scene_light_desc* target=update->index<HENKA_SCENE_MAX_LOCAL_LIGHTS?
            &scene->local_lights[update->index]:
            &scene->extended_lights.entries[henka_local_light_find(&scene->extended_lights,update->index)].light;
        target->position=update->position;target->direction=update->direction;
        if(target->upper_cutoff.enabled)target->upper_cutoff.up=update->upper_cutoff_up;
    }
    (void)henka_scene_bump_render_revision(scene);
    return HENKA_SUCCESS;
}
henka_result henka_scene_remove_light(henka_scene* scene,uint32_t index)
{
    if(!scene||scene->destroyed)return HENKA_ERROR_INVALID_ARGUMENT;
    henka_scene_light_desc existing;
    if(henka_scene_get_light(scene,index,&existing)!=HENKA_SUCCESS)return HENKA_ERROR_INVALID_ARGUMENT;
    if(!henka_scene_render_revision_available(scene))return HENKA_ERROR_LIMIT;
    henka_result r=HENKA_SUCCESS;
    if(index<HENKA_SCENE_MAX_LOCAL_LIGHTS){memset(&scene->local_lights[index],0,sizeof(scene->local_lights[index]));scene->local_light_active[index]=false;}
    else r=henka_local_light_remove(&scene->extended_lights,index);
    if(r==HENKA_SUCCESS)henka_scene_bump_render_revision(scene);
    return r;
}
henka_result henka_scene_get_light(const henka_scene* scene,uint32_t index,henka_scene_light_desc* out)
{
    if(!scene||scene->destroyed||!out)return HENKA_ERROR_INVALID_ARGUMENT;
    if(index>=HENKA_SCENE_MAX_LOCAL_LIGHTS)return henka_local_light_get(&scene->extended_lights,index,out);
    if(!scene->local_light_active[index])return HENKA_ERROR_INVALID_ARGUMENT;
    *out=scene->local_lights[index];return HENKA_SUCCESS;
}

static bool henka_scene_light_equal(const henka_scene_light_desc* left,const henka_scene_light_desc* right)
{
    return left!=NULL && right!=NULL && henka_local_light_desc_equal(left,right);
}

static bool henka_scene_reflection_probe_equal(
    const henka_scene_reflection_probe_desc* left,
    const henka_scene_reflection_probe_desc* right)
{
    return left != NULL && right != NULL &&
        left->position.x == right->position.x &&
        left->position.y == right->position.y &&
        left->position.z == right->position.z &&
        left->extents.x == right->extents.x &&
        left->extents.y == right->extents.y &&
        left->extents.z == right->extents.z &&
        left->influence == right->influence &&
        left->enabled == right->enabled &&
        left->box_projection == right->box_projection;
}

henka_result henka_scene_render_resources_validate(
    const henka_scene_render_resources* resources)
{
    uint32_t index;

    if (resources == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (index = 0U; index < HENKA_SCENE_MAX_LOCAL_LIGHTS; ++index)
    {
        henka_scene_light_desc light = resources->local_lights[index];
        if (resources->local_light_active[index] &&
            henka_scene_validate_light(&light) != HENKA_SUCCESS)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    for (index = 0U; index < HENKA_SCENE_MAX_REFLECTION_PROBES; ++index)
    {
        if (resources->reflection_probe_active[index] &&
            henka_scene_validate_reflection_probe(&resources->reflection_probes[index]) !=
                HENKA_SUCCESS)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    return HENKA_SUCCESS;
}

henka_result henka_scene_set_render_resources(
    henka_scene* scene,
    henka_scene_render_resources resources)
{
    henka_scene_render_resources normalized = henka_scene_render_resources_default();
    uint32_t index;

    if (henka_scene_render_resources_validate(&resources) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (index = 0U; index < HENKA_SCENE_MAX_LOCAL_LIGHTS; ++index)
    {
        if (resources.local_light_active[index])
        {
            normalized.local_light_active[index] = true;
            normalized.local_lights[index] = resources.local_lights[index];
            if (henka_scene_validate_light(&normalized.local_lights[index]) != HENKA_SUCCESS)
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
        }
    }
    for (index = 0U; index < HENKA_SCENE_MAX_REFLECTION_PROBES; ++index)
    {
        if (resources.reflection_probe_active[index])
        {
            normalized.reflection_probe_active[index] = true;
            normalized.reflection_probes[index] = resources.reflection_probes[index];
        }
    }
    if (scene == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!henka_scene_render_revision_available(scene))
    {
        return HENKA_ERROR_LIMIT;
    }
    for (index = 0U; index < HENKA_SCENE_MAX_LOCAL_LIGHTS; ++index)
    {
        if (scene->local_light_active[index] != normalized.local_light_active[index] ||
            (normalized.local_light_active[index] &&
                !henka_scene_light_equal(
                    &scene->local_lights[index], &normalized.local_lights[index])))
        {
            goto changed;
        }
    }
    for (index = 0U; index < HENKA_SCENE_MAX_REFLECTION_PROBES; ++index)
    {
        if (scene->reflection_probe_active[index] != normalized.reflection_probe_active[index] ||
            (normalized.reflection_probe_active[index] &&
                !henka_scene_reflection_probe_equal(
                    &scene->reflection_probes[index], &normalized.reflection_probes[index])))
        {
            goto changed;
        }
    }
    return HENKA_SUCCESS;

changed:
    memcpy(scene->local_lights, normalized.local_lights, sizeof(scene->local_lights));
    memcpy(scene->local_light_active, normalized.local_light_active,
        sizeof(scene->local_light_active));
    memcpy(scene->reflection_probes, normalized.reflection_probes,
        sizeof(scene->reflection_probes));
    memcpy(scene->reflection_probe_active, normalized.reflection_probe_active,
        sizeof(scene->reflection_probe_active));
    henka_scene_bump_render_revision(scene);
    return HENKA_SUCCESS;
}

henka_result henka_scene_get_render_resources(
    const henka_scene* scene,
    henka_scene_render_resources* out_resources)
{
    if (out_resources != NULL)
    {
        memset(out_resources, 0, sizeof(*out_resources));
    }
    if (scene == NULL || scene->destroyed || out_resources == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    memcpy(out_resources->local_lights, scene->local_lights,
        sizeof(out_resources->local_lights));
    memcpy(out_resources->local_light_active, scene->local_light_active,
        sizeof(out_resources->local_light_active));
    memcpy(out_resources->reflection_probes, scene->reflection_probes,
        sizeof(out_resources->reflection_probes));
    memcpy(out_resources->reflection_probe_active, scene->reflection_probe_active,
        sizeof(out_resources->reflection_probe_active));
    return HENKA_SUCCESS;
}

henka_result henka_scene_set_fog(henka_scene* scene, henka_scene_fog_desc fog)
{
    if (scene == NULL ||
        fog.mode < HENKA_SCENE_FOG_LINEAR ||
        fog.mode > HENKA_SCENE_FOG_EXPONENTIAL_SQUARED ||
        !henka_is_finite_float(fog.color.x) ||
        !henka_is_finite_float(fog.color.y) ||
        !henka_is_finite_float(fog.color.z) ||
        !henka_is_finite_float(fog.start_distance) ||
        !henka_is_finite_float(fog.end_distance) ||
        !henka_is_finite_float(fog.density) ||
        fog.color.x < 0.0f || fog.color.x > 16.0f ||
        fog.color.y < 0.0f || fog.color.y > 16.0f ||
        fog.color.z < 0.0f || fog.color.z > 16.0f ||
        fog.start_distance < 0.0f || fog.start_distance > 65536.0f ||
        fog.end_distance <= fog.start_distance || fog.end_distance > 65536.0f ||
        fog.density < 0.0f || fog.density > 1.0f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!henka_scene_render_revision_available(scene))
    {
        return HENKA_ERROR_LIMIT;
    }

    scene->fog = fog;
    henka_scene_bump_render_revision(scene);
    return HENKA_SUCCESS;
}

henka_result henka_scene_get_fog(
    const henka_scene* scene,
    henka_scene_fog_desc* out_fog)
{
    if (scene == NULL || out_fog == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    *out_fog = scene->fog;
    return HENKA_SUCCESS;
}
