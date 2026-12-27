#ifndef SANDBOX3D_NATIVE_PAINT_TEXTURE_H
#define SANDBOX3D_NATIVE_PAINT_TEXTURE_H
#include "native_scene_metadata.h"
#include <henka/assets.h>
#include <henka/engine.h>
static inline henka_result sandbox3d_paint_texture(henka_engine* engine, const sandbox3d_tile* image,
    const char* expected, henka_texture** output)
{
    if (!output || !engine || !sandbox3d_tile_valid(image)) return HENKA_ERROR_INVALID_ARGUMENT;
    *output = NULL;
    henka_asset_manager* assets = henka_engine_get_asset_manager(engine);
    if (!assets) return HENKA_ERROR_INVALID_STATE;
    char identity[96];
    sandbox3d_paint_identity(image,identity,sizeof(identity));
    if (expected && strcmp(identity,expected)!=0) return HENKA_ERROR_ASSET_SOURCE;
    henka_asset_metadata metadata={0};
    if (henka_assets_get_texture_metadata_for_path(assets,identity,&metadata)==HENKA_SUCCESS)
    {
        if (!metadata.loaded || metadata.fallback || metadata.reload_supported) return HENKA_ERROR_ASSET_SOURCE;
        henka_texture* cached = NULL;
        const void* recipe = NULL;
        size_t size = 0;
        henka_result result = henka_assets_load_texture(assets,identity,&cached);
        if (result == HENKA_SUCCESS)
            result = henka_assets_get_runtime_texture_recipe(assets,cached,&recipe,&size);
        if (result != HENKA_SUCCESS) return result;
        /* The key is only an index. Never accept a different image on collision. */
        if (size != sizeof(*image) || memcmp(recipe,image,size)!=0) return HENKA_ERROR_ASSET_SOURCE;
        *output = cached;
        return HENKA_SUCCESS;
    }
    unsigned char rgba[SANDBOX3D_TILE*SANDBOX3D_TILE*4];
    sandbox3d_tile_rgba(image, true, rgba);
    const henka_texture_descriptor descriptor = henka_texture_descriptor_default_color();
    henka_texture* texture = NULL;
    henka_result result = henka_texture_create_from_rgba8_with_descriptor(engine,
        SANDBOX3D_TILE,SANDBOX3D_TILE,rgba,&descriptor,&texture);
    if (result == HENKA_SUCCESS)
        result = henka_assets_adopt_runtime_texture_with_recipe(
            assets,identity,texture,image,sizeof(*image),output);
    if (result != HENKA_SUCCESS) henka_texture_destroy(texture);
    return result;
}
static inline henka_result sandbox3d_capture_scene_applied_paint(
    henka_engine* engine,henka_scene* scene,henka_entity entity,bool* out_applied,sandbox3d_tile* out_tile)
{
    if (!engine || !scene || !out_applied || !out_tile) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_applied=false;
    /* A scene must be able to reconstruct the material authority, not merely
     * find it in today's manager cache. Runtime material definitions still
     * need their own durable definition contract. */
    henka_material material;
    sandbox3d_tile applied_tile={0};
    bool applied=false;
    if (henka_scene_get_entity_material(scene,entity,&material)!=HENKA_SUCCESS) return HENKA_ERROR_INVALID_STATE;
    {
        const henka_material_asset* asset=NULL;
        if (henka_scene_get_entity_material_asset(scene,entity,&asset)!=HENKA_SUCCESS)
            return HENKA_ERROR_INVALID_STATE;
        henka_asset_manager* assets=NULL;
        if (asset || material.base_color_texture) assets=henka_engine_get_asset_manager(engine);
        if (asset)
        {
            henka_asset_metadata definition;
            if (henka_assets_get_material_metadata(assets,asset,&definition)!=HENKA_SUCCESS ||
                !definition.loaded || definition.fallback || !definition.reload_supported)
                return HENKA_ERROR_INVALID_STATE;
        }
        if (material.base_color_texture)
        {
            henka_asset_metadata metadata;
            if (henka_assets_get_texture_metadata(assets,material.base_color_texture,&metadata)!=HENKA_SUCCESS ||
                !metadata.source_path || !metadata.loaded || metadata.fallback) return HENKA_ERROR_ASSET_SOURCE;
            if (sandbox3d_is_paint_path(metadata.source_path))
            {
                const void* bytes=NULL;size_t size=0U;
                henka_asset_metadata definition,shader;
                henka_material base={0};
                const henka_material default_material=henka_material_default();
                if (!asset || henka_assets_get_material_metadata(assets,asset,&definition)!=HENKA_SUCCESS ||
                    !sandbox3d_scene_metadata_is_native_material(definition.source_path) ||
                    henka_assets_get_material_asset_material(asset,&base)!=HENKA_SUCCESS ||
                    !base.name || !default_material.name || strcmp(base.name,default_material.name) ||
                    henka_assets_get_shader_metadata(assets,base.shader,&shader)!=HENKA_SUCCESS ||
                    !shader.source_path || strcmp(shader.source_path,"assets/shaders/basic_lit.vert + assets/shaders/basic_lit.frag"))
                    return HENKA_ERROR_INVALID_STATE;
                if (henka_assets_get_runtime_texture_recipe(assets,material.base_color_texture,&bytes,&size)!=HENKA_SUCCESS ||
                    size!=sizeof(applied_tile) || !bytes) return HENKA_ERROR_ASSET_SOURCE;
                memcpy(&applied_tile,bytes,size);
                char expected[96];
                if (!sandbox3d_tile_valid(&applied_tile)) return HENKA_ERROR_ASSET_SOURCE;
                sandbox3d_paint_identity(&applied_tile,expected,sizeof(expected));
                if (strcmp(expected,metadata.source_path)) return HENKA_ERROR_ASSET_SOURCE;
                applied=true;
            }
        }
    }
    *out_applied=applied;
    if (applied) *out_tile=applied_tile;
    return HENKA_SUCCESS;
}
#endif
