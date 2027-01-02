#include "native_authoring_project.h"
#include "native_paint_texture.h"
#include <henka/memory.h>
#include <henka/persistence.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

float sandbox3d_material_editor_clamp(float value, float minimum, float maximum)
{
    return value < minimum ? minimum : (value > maximum ? maximum : value);
}

bool sandbox3d_file_exists(const char* path)
{
    FILE* file;

    if (path == NULL || path[0] == '\0')
    {
        return false;
    }
#if defined(_WIN32)
    if (fopen_s(&file, path, "rb") != 0)
    {
        return false;
    }
#else
    file = fopen(path, "rb");
    if (file == NULL)
    {
        return false;
    }
#endif
    fclose(file);
    return true;
}

static char* sandbox3d_native_material_sidecar_path(const char* project_path)
{
    size_t length;
    char* path;

    if (project_path == NULL || project_path[0] == '\0')
    {
        return NULL;
    }
    length = strlen(project_path);
    if (length > SIZE_MAX - 10U)
    {
        return NULL;
    }
    path = henka_calloc(length + 10U, sizeof(*path));
    if (path == NULL)
    {
        return NULL;
    }
    (void)snprintf(path, length + 10U, "%s.material", project_path);
    return path;
}

bool sandbox3d_native_runtime_texture_exists(
    const henka_asset_manager* assets,
    const char* identity)
{
    size_t index;

    if (assets == NULL || identity == NULL || identity[0] == '\0')
    {
        return false;
    }
    for (index = 0U; index < henka_assets_get_metadata_count(assets); ++index)
    {
        henka_asset_metadata metadata;
        memset(&metadata, 0, sizeof(metadata));
        if (henka_assets_get_metadata_at_index(assets, index, &metadata) == HENKA_SUCCESS &&
            metadata.type == HENKA_ASSET_TYPE_TEXTURE &&
            metadata.source_path != NULL &&
            strcmp(metadata.source_path, identity) == 0 &&
            metadata.loaded && !metadata.fallback && !metadata.reload_supported)
        {
            return true;
        }
    }
    return false;
}

henka_result sandbox3d_ensure_native_detail_texture(
    henka_engine* engine,
    const char* identity,
    henka_texture** out_texture)
{
    henka_asset_manager* assets;
    henka_texture_descriptor descriptor;
    henka_texture* texture = NULL;
    unsigned char* pixels = NULL;
    size_t pixel_count;
    size_t byte_count;
    int x;
    int y;
    henka_result result;

    if (out_texture != NULL) *out_texture = NULL;
    if (engine == NULL || identity == NULL || identity[0] == '\0' || out_texture == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    assets = henka_engine_get_asset_manager(engine);
    if (sandbox3d_native_runtime_texture_exists(assets, identity))
    {
        return henka_assets_load_texture(assets, identity, out_texture);
    }
    pixel_count = 64U * 64U;
    if (pixel_count > SIZE_MAX / 4U)
    {
        return HENKA_ERROR_LIMIT;
    }
    byte_count = pixel_count * 4U;
    pixels = henka_calloc(byte_count, sizeof(*pixels));
    if (pixels == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    for (y = 0; y < 64; ++y)
    {
        for (x = 0; x < 64; ++x)
        {
            const float u = (float)x / 63.0f;
            const float v = (float)y / 63.0f;
            const float dx = 0.18f * sinf(u * 18.0f + v * 7.0f);
            const float dy = 0.18f * cosf(v * 16.0f - u * 5.0f);
            const float dz = sqrtf(fmaxf(0.0f, 1.0f - dx * dx - dy * dy));
            const size_t offset = ((size_t)y * 64U + (size_t)x) * 4U;
            pixels[offset + 0U] = (unsigned char)(128.0f + dx * 127.0f);
            pixels[offset + 1U] = (unsigned char)(128.0f + dy * 127.0f);
            pixels[offset + 2U] = (unsigned char)(dz * 255.0f);
            pixels[offset + 3U] = 255U;
        }
    }
    descriptor = henka_texture_descriptor_default_normal();
    result = henka_texture_create_from_rgba8_with_descriptor(
        engine, 64, 64, pixels, &descriptor, &texture);
    henka_free(pixels);
    if (result == HENKA_SUCCESS)
    {
        result = henka_assets_adopt_runtime_texture(assets, identity, texture, out_texture);
        if (result != HENKA_SUCCESS)
        {
            henka_texture_destroy(texture);
        }
    }
    return result;
}

henka_result sandbox3d_ensure_native_surface_texture(
    henka_engine* engine,
    const char* identity,
    henka_texture** out_texture)
{
    henka_asset_manager* assets;
    henka_texture_descriptor descriptor;
    henka_texture* texture = NULL;
    unsigned char* pixels = NULL;
    size_t byte_count;
    int x;
    int y;
    henka_result result;

    if (out_texture != NULL) *out_texture = NULL;
    if (engine == NULL || identity == NULL || identity[0] == '\0' || out_texture == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    assets = henka_engine_get_asset_manager(engine);
    if (sandbox3d_native_runtime_texture_exists(assets, identity))
    {
        return henka_assets_load_texture(assets, identity, out_texture);
    }
    byte_count = 64U * 64U * 4U;
    pixels = henka_calloc(byte_count, sizeof(*pixels));
    if (pixels == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    for (y = 0; y < 64; ++y)
    {
        for (x = 0; x < 64; ++x)
        {
            const float u = (float)x / 63.0f;
            const float v = (float)y / 63.0f;
            const float macro = 0.5f + 0.5f * sinf(u * 12.0f + v * 7.0f);
            const float roughness = sandbox3d_material_editor_clamp(
                0.38f + macro * 0.34f + 0.08f * cosf(v * 19.0f), 0.12f, 0.92f);
            const float metallic = sandbox3d_material_editor_clamp(
                0.08f + 0.05f * sinf(v * 9.0f - u * 11.0f), 0.0f, 1.0f);
            const size_t offset = ((size_t)y * 64U + (size_t)x) * 4U;
            pixels[offset + 0U] = 255U;
            pixels[offset + 1U] = (unsigned char)(roughness * 255.0f);
            pixels[offset + 2U] = (unsigned char)(metallic * 255.0f);
            pixels[offset + 3U] = 255U;
        }
    }
    descriptor = henka_texture_descriptor_default_data();
    descriptor.usage = HENKA_TEXTURE_USAGE_METALLIC_ROUGHNESS;
    descriptor.generate_mipmaps = true;
    descriptor.wrap_u = HENKA_TEXTURE_WRAP_REPEAT;
    descriptor.wrap_v = HENKA_TEXTURE_WRAP_REPEAT;
    descriptor.min_filter = HENKA_TEXTURE_FILTER_LINEAR_MIPMAP_LINEAR;
    result = henka_texture_create_from_rgba8_with_descriptor(
        engine, 64, 64, pixels, &descriptor, &texture);
    henka_free(pixels);
    if (result == HENKA_SUCCESS)
    {
        result = henka_assets_adopt_runtime_texture(assets, identity, texture, out_texture);
        if (result != HENKA_SUCCESS)
        {
            henka_texture_destroy(texture);
        }
    }
    return result;
}

static henka_result sandbox3d_load_native_material_texture(
    henka_engine* engine,
    henka_settings* settings,
    henka_material_instance* candidate,
    const char* key,
    henka_material_texture_slot slot,
    henka_material_instance_parameter parameter)
{
    henka_texture* texture = NULL;
    const char* path;
    henka_result result;

    if (engine == NULL || settings == NULL || candidate == NULL || key == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    path = henka_settings_get_string(settings, key, NULL);
    if (path == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (path[0] == '\0')
    {
        return henka_assets_material_instance_reset_override(candidate, parameter);
    }
    if (sandbox3d_is_paint_path(path))
    {
        if (slot != HENKA_MATERIAL_TEXTURE_SLOT_BASE_COLOR ||
            henka_settings_get_int(settings,"material.version",0) != 3) return HENKA_ERROR_ASSET_SOURCE;
        sandbox3d_tile image;
        result = sandbox3d_tile_read_index(&image,settings,SIZE_MAX);
        if (result == HENKA_SUCCESS) result = sandbox3d_paint_texture(engine,&image,path,&texture);
    }
    else if (strncmp(path, "runtime/native-authoring/", 25U) == 0)
    {
        /* Native material sidecars retain the recipe identity, not pixels.
         * Recreate each supported runtime-authored texture with the same
         * semantic descriptor before assigning it to its material slot. */
        result = strstr(path, "/surface-metallic-roughness") != NULL
            ? sandbox3d_ensure_native_surface_texture(engine, path, &texture)
            : sandbox3d_ensure_native_detail_texture(engine, path, &texture);
    }
    else
    {
        result = henka_assets_load_texture(
            henka_engine_get_asset_manager(engine), path, &texture);
    }
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    return henka_assets_material_instance_set_texture(candidate, slot, texture);
}

static bool sandbox3d_project_has_native_material(const char* project_path)
{
    henka_settings* settings = NULL;
    bool present = false;
    if (henka_settings_create(&settings) == HENKA_SUCCESS &&
        henka_settings_load_file(settings, project_path) == HENKA_SUCCESS)
    {
        if (henka_settings_get_int(settings, "project.version", 0) >= 3)
            present = henka_settings_has_key(settings, "material.version");
        else
        {
            char* sidecar = sandbox3d_native_material_sidecar_path(project_path);
            present = sidecar != NULL && sandbox3d_file_exists(sidecar);
            henka_free(sidecar);
        }
    }
    henka_settings_destroy(settings);
    return present;
}

static henka_result sandbox3d_glass_project_map_copy(
    const henka_settings* source, henka_settings* target, const char* prefix, bool writing)
{
    const size_t prefix_size=strlen(prefix);
    for (size_t i=0;i<henka_settings_get_entry_count(source);++i)
    {
        const char *key=NULL,*value=NULL;
        henka_result r=henka_settings_get_entry_at(source,i,&key,&value);
        if (r!=HENKA_SUCCESS) return r;
        if (writing)
        {
            char qualified[160];
            const int n=snprintf(qualified,sizeof(qualified),"%s%s",prefix,key);
            if (n<0 || (size_t)n>=sizeof(qualified)) return HENKA_ERROR_LIMIT;
            r=henka_settings_set_string(target,qualified,value);
        }
        else if (!strncmp(key,prefix,prefix_size) && key[prefix_size])
            r=henka_settings_set_string(target,key+prefix_size,value);
        if (r!=HENKA_SUCCESS) return r;
    }
    return HENKA_SUCCESS;
}

henka_result sandbox3d_encode_thin_glass_project_material(
    henka_asset_manager* assets, const henka_material_instance* instance,
    henka_settings* settings)
{
    if (!assets || !instance || !settings) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_material base = {0};
    henka_material effective = {0};
    henka_result r=henka_assets_get_material_asset_material(instance->definition,&base);
    if (r==HENKA_SUCCESS) r=henka_assets_get_material_instance_material(instance,&effective);
    if (r==HENKA_SUCCESS && (base.type!=HENKA_MATERIAL_TYPE_NEUTRAL_THIN_GLASS ||
        effective.type!=HENKA_MATERIAL_TYPE_NEUTRAL_THIN_GLASS ||
        !sandbox3d_native_basic_material(assets,&base) || !sandbox3d_native_basic_material(assets,&effective)))
        r=HENKA_ERROR_ASSET_SOURCE;
    henka_settings *base_map=NULL,*effective_map=NULL;
    if (r==HENKA_SUCCESS) r=henka_assets_encode_native_material_settings(assets,&base,&base_map);
    if (r==HENKA_SUCCESS) r=henka_assets_encode_native_material_settings(assets,&effective,&effective_map);
    if (r==HENKA_SUCCESS) r=henka_settings_set_int(settings,"material.version",4);
    if (r==HENKA_SUCCESS) r=sandbox3d_glass_project_map_copy(base_map,settings,"glass.base.",true);
    if (r==HENKA_SUCCESS) r=sandbox3d_glass_project_map_copy(effective_map,settings,"glass.effective.",true);
    henka_settings_destroy(base_map);henka_settings_destroy(effective_map);
    return r;
}

static henka_result sandbox3d_decode_thin_glass_project_material(
    henka_engine* engine, const henka_settings* settings, henka_material_instance* out_instance)
{
    henka_asset_manager* assets=henka_engine_get_asset_manager(engine);
    henka_settings *base_map=NULL,*effective_map=NULL;
    henka_material material_template = {0};
    henka_material base = {0};
    henka_material effective = {0};
    henka_material_asset* definition=NULL;
    henka_result r=henka_settings_create(&base_map);
    if (r==HENKA_SUCCESS) r=henka_settings_create(&effective_map);
    if (r==HENKA_SUCCESS) r=sandbox3d_glass_project_map_copy(settings,base_map,"glass.base.",false);
    if (r==HENKA_SUCCESS) r=sandbox3d_glass_project_map_copy(settings,effective_map,"glass.effective.",false);
    if (r==HENKA_SUCCESS &&
        (henka_settings_get_int(base_map,"part.0.material.type",-1)!=HENKA_MATERIAL_TYPE_NEUTRAL_THIN_GLASS ||
         henka_settings_get_int(effective_map,"part.0.material.type",-1)!=HENKA_MATERIAL_TYPE_NEUTRAL_THIN_GLASS))
        r=HENKA_ERROR_ASSET_SOURCE;
    if (r==HENKA_SUCCESS) r=henka_assets_load_builtin_native_material_template(
        assets,HENKA_MATERIAL_TYPE_NEUTRAL_THIN_GLASS,&material_template);
    if (r==HENKA_SUCCESS) r=henka_assets_decode_native_material_settings_in_root(
        assets,henka_engine_get_user_data_base_path(engine),base_map,&material_template,&base);
    if (r==HENKA_SUCCESS) r=henka_assets_decode_native_material_settings_in_root(
        assets,henka_engine_get_user_data_base_path(engine),effective_map,&material_template,&effective);
    if (r==HENKA_SUCCESS) r=sandbox3d_adopt_scene_editable_material(assets,&base,HENKA_INVALID_ENTITY,&definition);
    if (r==HENKA_SUCCESS) r=henka_assets_material_instance_from_effective(definition,&effective,out_instance);
    henka_settings_destroy(base_map);henka_settings_destroy(effective_map);
    return r;
}

henka_result sandbox3d_decode_native_authoring_material(
    henka_engine* engine,
    const henka_material_instance* seed,
    const char* project_path,
    henka_material_instance* out_instance,
    bool* out_present)
{
    henka_settings* settings = NULL;
    henka_material_instance candidate;
    henka_texture* normal_texture = NULL;
    const char* normal_path;
    char* sidecar_path = NULL;
    int version;
    henka_result result;

    if (out_instance != NULL) memset(out_instance, 0, sizeof(*out_instance));
    if (out_present != NULL) *out_present = false;
    if (engine == NULL || seed == NULL || project_path == NULL || out_instance == NULL || out_present == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_settings_create(&settings);
    if (result != HENKA_SUCCESS) return result;
    result = henka_settings_load_file(settings, project_path);
    if (result == HENKA_SUCCESS && henka_settings_get_int(settings, "project.version", 0) >= 3)
    {
        if (!henka_settings_has_key(settings, "material.version"))
        {
            henka_settings_destroy(settings);
            return HENKA_SUCCESS;
        }
    }
    else if (result == HENKA_SUCCESS)
    {
        /* Version 1/2 projects retain the original independent sidecar format. */
        sidecar_path = sandbox3d_native_material_sidecar_path(project_path);
        if (sidecar_path == NULL)
        {
            henka_settings_destroy(settings);
            return HENKA_ERROR_OUT_OF_MEMORY;
        }
        result = henka_settings_load_file(settings, sidecar_path);
        henka_free(sidecar_path);
        if (result == HENKA_ERROR_ASSET_SOURCE)
        {
            henka_settings_destroy(settings);
            return HENKA_SUCCESS;
        }
    }
    version = result == HENKA_SUCCESS ? henka_settings_get_int(settings, "material.version", 0) : 0;
    for (size_t i=0U; result==HENKA_SUCCESS && i<henka_settings_get_entry_count(settings); ++i)
    {
        const char *key=NULL,*value=NULL;
        result=henka_settings_get_entry_at(settings,i,&key,&value);
        if (result==HENKA_SUCCESS && !strncmp(key,"glass.",6U) &&
            (version!=4 || (strncmp(key,"glass.base.",11U) && strncmp(key,"glass.effective.",16U))))
            result=HENKA_ERROR_ASSET_SOURCE;
    }
    if (result==HENKA_SUCCESS && version==4)
    {
        result=sandbox3d_decode_thin_glass_project_material(engine,settings,out_instance);
        henka_settings_destroy(settings);
        if (result==HENKA_SUCCESS) *out_present=true;
        return result;
    }

    if (result == HENKA_SUCCESS && version == 3 &&
        !sandbox3d_is_paint_path(henka_settings_get_string(settings,"texture.base_color.path",NULL)))
        result = HENKA_ERROR_ASSET_SOURCE;
    if (result == HENKA_SUCCESS && (version < 1 || version > 3))
    {
        result = HENKA_ERROR_UNKNOWN;
    }
    candidate = *seed;
    if (result == HENKA_SUCCESS)
    {
        const float red = henka_settings_get_float(settings, "base_color.r", NAN);
        const float green = henka_settings_get_float(settings, "base_color.g", NAN);
        const float blue = henka_settings_get_float(settings, "base_color.b", NAN);
        const float alpha = henka_settings_get_float(settings, "base_color.a", NAN);
        if (!isfinite(red) || !isfinite(green) || !isfinite(blue) || !isfinite(alpha))
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
        }
        else
        {
            result = henka_assets_material_instance_set_vec4(
                &candidate,
                HENKA_MATERIAL_INSTANCE_BASE_COLOR,
                (henka_vec4){red, green, blue, alpha});
        }
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_assets_material_instance_set_float(
            &candidate,
            HENKA_MATERIAL_INSTANCE_METALLIC,
            henka_settings_get_float(settings, "metallic", NAN));
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_assets_material_instance_set_float(
            &candidate,
            HENKA_MATERIAL_INSTANCE_ROUGHNESS,
            henka_settings_get_float(settings, "roughness", NAN));
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_assets_material_instance_set_float(
            &candidate,
            HENKA_MATERIAL_INSTANCE_EMISSIVE_STRENGTH,
            henka_settings_get_float(settings, "emissive_strength", NAN));
    }
    normal_path = result == HENKA_SUCCESS
        ? henka_settings_get_string(settings, "texture.normal.path", "")
        : "";
    if (result == HENKA_SUCCESS && sandbox3d_is_paint_path(normal_path)) result = HENKA_ERROR_ASSET_SOURCE;
    if (result == HENKA_SUCCESS && normal_path != NULL && normal_path[0] != '\0')
    {
        result = strncmp(normal_path, "runtime/native-authoring/", 25U) == 0
            ? sandbox3d_ensure_native_detail_texture(engine, normal_path, &normal_texture)
            : henka_assets_load_texture(
                henka_engine_get_asset_manager(engine), normal_path, &normal_texture);
        if (result == HENKA_SUCCESS)
        {
            result = henka_assets_material_instance_set_texture(
                &candidate, HENKA_MATERIAL_TEXTURE_SLOT_NORMAL, normal_texture);
        }
    }
    else if (result == HENKA_SUCCESS)
    {
        result = henka_assets_material_instance_reset_override(
            &candidate, HENKA_MATERIAL_INSTANCE_NORMAL_TEXTURE);
    }
    if (result == HENKA_SUCCESS && version >= 2)
    {
        const float specular_factor = henka_settings_get_float(settings, "specular_factor", NAN);
        const float ior = henka_settings_get_float(settings, "ior", NAN);
        const float transmission = henka_settings_get_float(settings, "transmission", NAN);
        const float normal_scale = henka_settings_get_float(settings, "normal_scale", NAN);
        const float occlusion_strength = henka_settings_get_float(settings, "occlusion_strength", NAN);
        const float clearcoat = henka_settings_get_float(settings, "clearcoat", NAN);
        const float clearcoat_roughness = henka_settings_get_float(settings, "clearcoat_roughness", NAN);
        const float alpha_cutoff = henka_settings_get_float(settings, "alpha_cutoff", NAN);
        const float sheen_roughness = henka_settings_get_float(settings, "sheen_roughness", NAN);
        const float thickness = henka_settings_get_float(settings, "thickness", NAN);
        const float attenuation_distance = henka_settings_get_float(settings, "attenuation_distance", NAN);
        const float subsurface = henka_settings_get_float(settings, "subsurface", NAN);

        if (!isfinite(specular_factor) || !isfinite(ior) || !isfinite(transmission) ||
            !isfinite(normal_scale) || !isfinite(occlusion_strength) || !isfinite(clearcoat) ||
            !isfinite(clearcoat_roughness) || !isfinite(alpha_cutoff) || !isfinite(sheen_roughness) ||
            !isfinite(thickness) || !isfinite(attenuation_distance) || !isfinite(subsurface))
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
        }
        else
        {
            result = henka_assets_material_instance_set_float(
                &candidate, HENKA_MATERIAL_INSTANCE_SPECULAR_FACTOR, specular_factor);
            if (result == HENKA_SUCCESS) result = henka_assets_material_instance_set_float(
                &candidate, HENKA_MATERIAL_INSTANCE_IOR, ior);
            if (result == HENKA_SUCCESS) result = henka_assets_material_instance_set_float(
                &candidate, HENKA_MATERIAL_INSTANCE_TRANSMISSION, transmission);
            if (result == HENKA_SUCCESS) result = henka_assets_material_instance_set_float(
                &candidate, HENKA_MATERIAL_INSTANCE_NORMAL_SCALE, normal_scale);
            if (result == HENKA_SUCCESS) result = henka_assets_material_instance_set_float(
                &candidate, HENKA_MATERIAL_INSTANCE_OCCLUSION_STRENGTH, occlusion_strength);
            if (result == HENKA_SUCCESS) result = henka_assets_material_instance_set_float(
                &candidate, HENKA_MATERIAL_INSTANCE_CLEARCOAT, clearcoat);
            if (result == HENKA_SUCCESS) result = henka_assets_material_instance_set_float(
                &candidate, HENKA_MATERIAL_INSTANCE_CLEARCOAT_ROUGHNESS, clearcoat_roughness);
            if (result == HENKA_SUCCESS) result = henka_assets_material_instance_set_float(
                &candidate, HENKA_MATERIAL_INSTANCE_ALPHA_CUTOFF, alpha_cutoff);
            if (result == HENKA_SUCCESS) result = henka_assets_material_instance_set_float(
                &candidate, HENKA_MATERIAL_INSTANCE_SHEEN_ROUGHNESS, sheen_roughness);
            if (result == HENKA_SUCCESS) result = henka_assets_material_instance_set_float(
                &candidate, HENKA_MATERIAL_INSTANCE_THICKNESS, thickness);
            if (result == HENKA_SUCCESS) result = henka_assets_material_instance_set_float(
                &candidate, HENKA_MATERIAL_INSTANCE_ATTENUATION_DISTANCE, attenuation_distance);
            if (result == HENKA_SUCCESS) result = henka_assets_material_instance_set_float(
                &candidate, HENKA_MATERIAL_INSTANCE_SUBSURFACE, subsurface);
        }
    }
    if (result == HENKA_SUCCESS && version >= 2)
    {
        const henka_vec3 emissive_color = {
            henka_settings_get_float(settings, "emissive_color.r", NAN),
            henka_settings_get_float(settings, "emissive_color.g", NAN),
            henka_settings_get_float(settings, "emissive_color.b", NAN)};
        const henka_vec3 specular_color = {
            henka_settings_get_float(settings, "specular_color.r", NAN),
            henka_settings_get_float(settings, "specular_color.g", NAN),
            henka_settings_get_float(settings, "specular_color.b", NAN)};
        const henka_vec3 sheen_color = {
            henka_settings_get_float(settings, "sheen_color.r", NAN),
            henka_settings_get_float(settings, "sheen_color.g", NAN),
            henka_settings_get_float(settings, "sheen_color.b", NAN)};
        const henka_vec3 attenuation_color = {
            henka_settings_get_float(settings, "attenuation_color.r", NAN),
            henka_settings_get_float(settings, "attenuation_color.g", NAN),
            henka_settings_get_float(settings, "attenuation_color.b", NAN)};
        const henka_vec3 subsurface_color = {
            henka_settings_get_float(settings, "subsurface_color.r", NAN),
            henka_settings_get_float(settings, "subsurface_color.g", NAN),
            henka_settings_get_float(settings, "subsurface_color.b", NAN)};
        const int alpha_mode = henka_settings_get_int(settings, "alpha_mode", -1);

        if (!isfinite(emissive_color.x) || !isfinite(emissive_color.y) || !isfinite(emissive_color.z) ||
            !isfinite(specular_color.x) || !isfinite(specular_color.y) || !isfinite(specular_color.z) ||
            !isfinite(sheen_color.x) || !isfinite(sheen_color.y) || !isfinite(sheen_color.z) ||
            !isfinite(attenuation_color.x) || !isfinite(attenuation_color.y) || !isfinite(attenuation_color.z) ||
            !isfinite(subsurface_color.x) || !isfinite(subsurface_color.y) || !isfinite(subsurface_color.z) ||
            alpha_mode < (int)HENKA_MATERIAL_ALPHA_OPAQUE || alpha_mode > (int)HENKA_MATERIAL_ALPHA_BLENDED)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
        }
        else
        {
            result = henka_assets_material_instance_set_vec3(
                &candidate, HENKA_MATERIAL_INSTANCE_EMISSIVE_COLOR, emissive_color);
            if (result == HENKA_SUCCESS) result = henka_assets_material_instance_set_vec3(
                &candidate, HENKA_MATERIAL_INSTANCE_SPECULAR_COLOR, specular_color);
            if (result == HENKA_SUCCESS) result = henka_assets_material_instance_set_vec3(
                &candidate, HENKA_MATERIAL_INSTANCE_SHEEN_COLOR, sheen_color);
            if (result == HENKA_SUCCESS) result = henka_assets_material_instance_set_vec3(
                &candidate, HENKA_MATERIAL_INSTANCE_ATTENUATION_COLOR, attenuation_color);
            if (result == HENKA_SUCCESS) result = henka_assets_material_instance_set_vec3(
                &candidate, HENKA_MATERIAL_INSTANCE_SUBSURFACE_COLOR, subsurface_color);
            static const struct {
                const char* key;
                henka_material_instance_parameter parameter;
            } flags[] = {
                {"use_lighting", HENKA_MATERIAL_INSTANCE_USE_LIGHTING},
                {"depth_test", HENKA_MATERIAL_INSTANCE_DEPTH_TEST},
                {"double_sided", HENKA_MATERIAL_INSTANCE_DOUBLE_SIDED},
                {"cast_shadows", HENKA_MATERIAL_INSTANCE_CAST_SHADOWS},
                {"receive_shadows", HENKA_MATERIAL_INSTANCE_RECEIVE_SHADOWS}
            };
            for (size_t i=0; result == HENKA_SUCCESS && i < sizeof(flags)/sizeof(flags[0]); ++i)
            {
                bool value;
                if (!henka_settings_try_get_bool(settings, flags[i].key, &value))
                    result = HENKA_ERROR_ASSET_SOURCE;
                else result = henka_assets_material_instance_set_bool(&candidate, flags[i].parameter, value);
            }
            if (result == HENKA_SUCCESS) result = henka_assets_material_instance_set_alpha_mode(
                &candidate, (henka_material_alpha_mode)alpha_mode);
        }
    }
    if (result == HENKA_SUCCESS && version >= 2)
    {
        result = sandbox3d_load_native_material_texture(
            engine, settings, &candidate, "texture.base_color.path",
            HENKA_MATERIAL_TEXTURE_SLOT_BASE_COLOR, HENKA_MATERIAL_INSTANCE_BASE_COLOR_TEXTURE);
        if (result == HENKA_SUCCESS) result = sandbox3d_load_native_material_texture(
            engine, settings, &candidate, "texture.normal.path",
            HENKA_MATERIAL_TEXTURE_SLOT_NORMAL, HENKA_MATERIAL_INSTANCE_NORMAL_TEXTURE);
        if (result == HENKA_SUCCESS) result = sandbox3d_load_native_material_texture(
            engine, settings, &candidate, "texture.metallic_roughness.path",
            HENKA_MATERIAL_TEXTURE_SLOT_METALLIC_ROUGHNESS, HENKA_MATERIAL_INSTANCE_METALLIC_ROUGHNESS_TEXTURE);
        if (result == HENKA_SUCCESS) result = sandbox3d_load_native_material_texture(
            engine, settings, &candidate, "texture.occlusion.path",
            HENKA_MATERIAL_TEXTURE_SLOT_OCCLUSION, HENKA_MATERIAL_INSTANCE_OCCLUSION_TEXTURE);
        if (result == HENKA_SUCCESS) result = sandbox3d_load_native_material_texture(
            engine, settings, &candidate, "texture.emissive.path",
            HENKA_MATERIAL_TEXTURE_SLOT_EMISSIVE, HENKA_MATERIAL_INSTANCE_EMISSIVE_TEXTURE);
        if (result == HENKA_SUCCESS) result = sandbox3d_load_native_material_texture(
            engine, settings, &candidate, "texture.transmission.path",
            HENKA_MATERIAL_TEXTURE_SLOT_TRANSMISSION, HENKA_MATERIAL_INSTANCE_TRANSMISSION_TEXTURE);
        if (result == HENKA_SUCCESS) result = sandbox3d_load_native_material_texture(
            engine, settings, &candidate, "texture.thickness.path",
            HENKA_MATERIAL_TEXTURE_SLOT_THICKNESS, HENKA_MATERIAL_INSTANCE_THICKNESS_TEXTURE);
    }
    henka_settings_destroy(settings);
    if (result == HENKA_SUCCESS)
    {
        *out_instance = candidate;
        *out_present = true;
    }
    return result;
}

henka_result sandbox3d_restore_native_authoring_project(
    henka_engine* engine, henka_scene* scene, henka_entity entity,
    sandbox3d_authoring_object* object, const char* project_path,
    sandbox3d_material_editor_binding* bindings, size_t binding_count,
    sandbox3d_material_editor_binding** out_binding)
{
    if (out_binding == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_binding = NULL;
    if (engine == NULL || scene == NULL || project_path == NULL ||
        (bindings == NULL && binding_count != 0U))
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_result result = object == NULL ? HENKA_ERROR_UNKNOWN : HENKA_SUCCESS;
    henka_material_instance material_candidate = {0};
    henka_material effective_material = {0};
    sandbox3d_material_editor_binding* binding = NULL;
    bool material_present = false;
    if (result == HENKA_SUCCESS && sandbox3d_project_has_native_material(project_path))
    {
        /* Reserve the editor binding before the geometry transaction, but
         * do not promote the live scene material. Decode against a
         * separately staged native definition and instance instead. */
        result = sandbox3d_prepare_material_editor_binding(
            scene, entity, bindings,
            binding_count);
        if (result == HENKA_SUCCESS)
        {
            binding = sandbox3d_find_material_editor_binding(bindings, binding_count, entity);
            if (binding == NULL || binding->instance == NULL)
                result = HENKA_ERROR_ASSET_SOURCE;
        }
        henka_material_instance seed = {0};
        if (result == HENKA_SUCCESS)
        {
            const henka_material_asset* native_asset = sandbox3d_native_editable_material_asset(
                henka_engine_get_asset_manager(engine), scene, entity);
            if (native_asset != NULL && binding->instance->definition == native_asset)
                seed = *binding->instance;
            else
            {
                henka_material_asset* staged_asset = NULL;
                result = henka_scene_get_entity_material(scene, entity, &effective_material);
                if (result == HENKA_SUCCESS)
                    result = sandbox3d_adopt_scene_editable_material(
                        henka_engine_get_asset_manager(engine), &effective_material, entity, &staged_asset);
                if (result == HENKA_SUCCESS)
                    result = henka_assets_create_material_instance(staged_asset, &seed);
            }
        }
        if (result == HENKA_SUCCESS)
            result = sandbox3d_decode_native_authoring_material(
                engine, &seed, project_path, &material_candidate, &material_present);
        if (result == HENKA_SUCCESS && !material_present)
            result = HENKA_ERROR_ASSET_SOURCE;
        if (result == HENKA_SUCCESS)
            result = henka_assets_get_material_instance_material(&material_candidate, &effective_material);
    }
    if (result == HENKA_SUCCESS)
        result = sandbox3d_authoring_object_load_project_with_material_root(
            object, project_path, henka_engine_get_user_data_base_path(engine),
            material_present ? material_candidate.definition : NULL,
            material_present ? &effective_material : NULL);
    if (result == HENKA_SUCCESS && material_present)
    {
        /* A successful scene transaction has already published both the
         * geometry and effective material. Publish the reserved binding
         * without allocation or another fallible scene mutation. */
        binding->asset = (henka_material_asset*)material_candidate.definition;
        *binding->instance = material_candidate;
        sandbox3d_material_history_reset(binding);
        *out_binding = binding;
    }
    return result;
}
