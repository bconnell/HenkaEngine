#ifndef SANDBOX3D_NATIVE_MATERIAL_COMPARE_H
#define SANDBOX3D_NATIVE_MATERIAL_COMPARE_H
#include <henka/scene.h>
static inline bool sandbox3d_native_material_vec3_equal(
    henka_vec3 left,
    henka_vec3 right)
{
    return left.x == right.x && left.y == right.y && left.z == right.z;
}

static inline bool sandbox3d_native_material_vec4_equal(
    henka_vec4 left,
    henka_vec4 right)
{
    return left.x == right.x && left.y == right.y &&
        left.z == right.z && left.w == right.w;
}

static inline bool sandbox3d_native_material_scalars_equal(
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
        sandbox3d_native_material_vec4_equal(left->base_color, right->base_color) &&
        left->metallic == right->metallic &&
        left->roughness == right->roughness &&
        sandbox3d_native_material_vec3_equal(left->emissive_color, right->emissive_color) &&
        left->emissive_strength == right->emissive_strength &&
        left->specular_factor == right->specular_factor &&
        sandbox3d_native_material_vec3_equal(left->specular_color, right->specular_color) &&
        left->ior == right->ior &&
        left->transmission == right->transmission &&
        left->thickness == right->thickness &&
        left->attenuation_distance == right->attenuation_distance &&
        sandbox3d_native_material_vec3_equal(left->attenuation_color, right->attenuation_color) &&
        left->subsurface == right->subsurface &&
        sandbox3d_native_material_vec3_equal(left->subsurface_color, right->subsurface_color) &&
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
        sandbox3d_native_material_vec3_equal(left->sheen_color, right->sheen_color) &&
        left->sheen_roughness == right->sheen_roughness;
}

#endif
