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
static inline bool sandbox3d_native_basic_material(
    henka_asset_manager* assets,const henka_material* material)
{
    henka_asset_metadata shader={0};
    const henka_material standard=henka_material_default();
    if (material->type==HENKA_MATERIAL_TYPE_NEUTRAL_THIN_GLASS)
    {
        const henka_material glass=henka_material_neutral_thin_glass_default();
        return material->name && !strcmp(material->name,glass.name) &&
            henka_assets_is_builtin_neutral_thin_glass_shader(assets,material->shader);
    }
    return material->name && standard.name && !strcmp(material->name,standard.name) &&
        henka_assets_get_shader_metadata(assets,material->shader,&shader)==HENKA_SUCCESS &&
        shader.source_path && !strcmp(shader.source_path,"assets/shaders/basic_lit.vert + assets/shaders/basic_lit.frag");
}

/* HAMS stores relative material source identities, not cache residency.
 * Resolve only face-referenced slots against the explicit project root before
 * materializing geometry. The manager retains its ordinary immutable shared
 * asset ownership; no user material file or existing definition is changed. */
static inline henka_result sandbox3d_prepare_native_slot_materials(
    henka_engine* engine,const char* root,const henka_authoring_mesh* mesh)
{
    if (!engine || !root || !mesh) return HENKA_ERROR_INVALID_ARGUMENT;
    const size_t count=henka_authoring_mesh_get_material_slot_count(mesh);
    if (count==1U) return HENKA_SUCCESS;
    if (!count || count>SIZE_MAX/sizeof(const char*)) return HENKA_ERROR_LIMIT;
    const char** paths=henka_calloc(count,sizeof(*paths));
    if (!paths) return HENKA_ERROR_OUT_OF_MEMORY;
    henka_result r=henka_authoring_mesh_get_referenced_material_paths(mesh,paths,count);
    henka_asset_manager* assets=henka_engine_get_asset_manager(engine);
    if (!assets) r=HENKA_ERROR_INVALID_STATE;
    /* First check all required native files, including when a cache entry
     * happens to exist. Missing files cannot be hidden by a warm manager. */
    for (size_t i=1U; r==HENKA_SUCCESS && i<count; ++i)
    {
        if (!paths[i] || !sandbox3d_scene_metadata_is_native_material(paths[i])) continue;
        char* path=NULL;bool exists=false,regular=false;
        r=sandbox3d_project_path_validate_no_reparse_ancestors(root,paths[i]);
        if (r==HENKA_SUCCESS) r=henka_path_resolve_confined(root,paths[i],&path);
        if (r==HENKA_SUCCESS) r=sandbox3d_project_path_get_file_state(path,&exists,&regular);
        if (r==HENKA_SUCCESS && (!exists || !regular)) r=HENKA_ERROR_ASSET_SOURCE;
        henka_free(path);
    }
    for (size_t i=1U; r==HENKA_SUCCESS && i<count; ++i)
    {
        if (!paths[i]) continue;
        const henka_material_asset* cached=NULL;
        const henka_result lookup=henka_assets_get_material_asset_for_path(assets,paths[i],&cached);
        henka_material material={0};
        if (lookup==HENKA_SUCCESS)
        {
            henka_asset_metadata metadata={0};
            r=henka_assets_get_material_metadata(assets,cached,&metadata);
            if (r==HENKA_SUCCESS && (!metadata.loaded || metadata.fallback || !metadata.reload_supported))
                r=HENKA_ERROR_ASSET_SOURCE;
            if (r==HENKA_SUCCESS) r=henka_assets_get_material_asset_material(cached,&material);
        }
        else if (lookup!=HENKA_ERROR_UNKNOWN) r=lookup;
        if (r!=HENKA_SUCCESS) break;
        if (!sandbox3d_scene_metadata_is_native_material(paths[i]))
        {
            /* Other reloadable source kinds may already have been registered
             * by their own loader; do not guess how to reconstruct them. */
            if (!cached) r=HENKA_ERROR_ASSET_SOURCE;
            continue;
        }
        henka_material_asset* loaded=NULL;
        /* Explicit native built-in selection on a cold load; a warm asset
         * retains its exact cached shader and physical source authority. */
        if (r==HENKA_SUCCESS)
            r=cached?henka_assets_load_native_material_asset(assets,root,paths[i],&material,&loaded):
                henka_assets_load_native_material_asset_builtin(assets,root,paths[i],&loaded);
        if (r==HENKA_SUCCESS && (!loaded || (cached && cached!=loaded))) r=HENKA_ERROR_ASSET_SOURCE;
        if (r==HENKA_SUCCESS) r=henka_assets_get_material_asset_material(loaded,&material);
        if (r==HENKA_SUCCESS) r=henka_assets_validate_project_material_texture_sources(assets,root,&material);
    }
    henka_free(paths);
    return r;
}

/* A content-derived index avoids entity-ID reuse across scenes. Equality
 * is checked against the full settings map, never inferred from the hash. */
static inline henka_result sandbox3d_native_material_identity(
    const henka_settings* definition,char* identity,size_t bytes)
{
    if (!definition || !identity || !bytes) return HENKA_ERROR_INVALID_ARGUMENT;
    uint64_t combined=UINT64_C(14695981039346656037);
    for (size_t i=0;i<henka_settings_get_entry_count(definition);++i)
    {
        const char *key=NULL,*value=NULL;
        henka_result r=henka_settings_get_entry_at(definition,i,&key,&value);
        if (r!=HENKA_SUCCESS) return r;
        uint64_t hash=UINT64_C(14695981039346656037);
        const char* texts[]={key,value};
        for (size_t j=0;j<2U;++j)
        {
            for (const unsigned char* ch=(const unsigned char*)texts[j];*ch;++ch) hash=(hash^*ch)*UINT64_C(1099511628211);
            hash*=UINT64_C(1099511628211);
        }
        combined^=hash;
    }
    int n=snprintf(identity,bytes,"runtime/native-authoring/material-v1/%016llx/material",(unsigned long long)combined);
    return n<0 || (size_t)n>=bytes?HENKA_ERROR_LIMIT:HENKA_SUCCESS;
}

/* An existing canonical native runtime definition is already owned. This
 * read-only recognition never adopts a material or changes its instance. */
static inline const henka_material_asset* sandbox3d_native_editable_material_asset(
    henka_asset_manager* assets,const henka_scene* scene,henka_entity entity)
{
    const henka_material_asset* asset=NULL;
    henka_asset_metadata metadata={0};
    if (!assets || !scene || henka_scene_get_entity_material_asset(scene,entity,&asset)!=HENKA_SUCCESS || !asset ||
        henka_assets_get_material_metadata(assets,asset,&metadata)!=HENKA_SUCCESS ||
        !metadata.loaded || metadata.fallback || metadata.reload_supported ||
        !sandbox3d_scene_runtime_material_path(metadata.source_path)) return NULL;
    return asset;
}

static inline henka_result sandbox3d_adopt_scene_editable_material(
    henka_asset_manager* assets,const henka_material* material,henka_entity entity,
    henka_material_asset** output)
{
    if (!assets || !material || !output || *output) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_settings* definition=NULL;
    char identity[96];
    henka_result r=sandbox3d_native_basic_material(assets,material)
        ? henka_assets_encode_native_material_settings(assets,material,&definition)
        : HENKA_ERROR_INVALID_STATE;
    if (r==HENKA_SUCCESS)
    {
        r=sandbox3d_native_material_identity(definition,identity,sizeof(identity));
        if (r==HENKA_SUCCESS)
        {
            const henka_material_asset* existing=NULL;
            r=henka_assets_get_material_asset_for_path(assets,identity,&existing);
            if (r==HENKA_SUCCESS)
            {
                henka_material actual={0};
                henka_asset_metadata metadata={0};
                henka_settings* canonical=NULL;
                r=henka_assets_get_material_metadata(assets,existing,&metadata);
                if (r==HENKA_SUCCESS && (metadata.reload_supported || !metadata.loaded || metadata.fallback))
                    r=HENKA_ERROR_ASSET_SOURCE;
                if (r==HENKA_SUCCESS) r=henka_assets_get_material_asset_material(existing,&actual);
                if (r==HENKA_SUCCESS && !sandbox3d_native_basic_material(assets,&actual)) r=HENKA_ERROR_ASSET_SOURCE;
                if (r==HENKA_SUCCESS) r=henka_assets_encode_native_material_settings(assets,&actual,&canonical);
                if (r==HENKA_SUCCESS && !henka_settings_equal(canonical,definition)) r=HENKA_ERROR_ASSET_SOURCE;
                henka_settings_destroy(canonical);
                if (r==HENKA_SUCCESS) *output=(henka_material_asset*)existing;
            }
            else if (r==HENKA_ERROR_UNKNOWN)
                r=henka_assets_adopt_runtime_material(assets,identity,material,output);
        }
        henka_settings_destroy(definition);
        return r;
    }
    /* Preserve existing interactive editing for nonportable materials. Such
     * definitions still fail closed at scene save rather than losing data. */
    if (r==HENKA_ERROR_OUT_OF_MEMORY || material->type==HENKA_MATERIAL_TYPE_NEUTRAL_THIN_GLASS) return r;
    int n=snprintf(identity,sizeof(identity),"runtime/native-authoring/%llu/material",(unsigned long long)entity);
    if (n<0 || (size_t)n>=sizeof(identity)) return HENKA_ERROR_LIMIT;
    return henka_assets_adopt_runtime_material(assets,identity,material,output);
}

static inline henka_result sandbox3d_capture_scene_material(
    henka_engine* engine,henka_scene* scene,henka_entity entity,bool* out_applied,sandbox3d_tile* out_tile,
    henka_settings** out_definition,char* identity,size_t identity_bytes)
{
    if (!engine || !scene || !out_applied || !out_tile || !out_definition || *out_definition ||
        !identity || !identity_bytes) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_applied=false;identity[0]=0;
    henka_material material,base={0};
    const henka_material_asset* asset=NULL;
    henka_asset_metadata definition={0};
    sandbox3d_tile applied_tile={0};
    bool applied=false,runtime=false;
    if (henka_scene_get_entity_material(scene,entity,&material)!=HENKA_SUCCESS ||
        henka_scene_get_entity_material_asset(scene,entity,&asset)!=HENKA_SUCCESS)
        return HENKA_ERROR_INVALID_STATE;
    henka_asset_manager* assets=(asset || material.base_color_texture)?henka_engine_get_asset_manager(engine):NULL;
    if (asset)
    {
        if (henka_assets_get_material_metadata(assets,asset,&definition)!=HENKA_SUCCESS ||
            !definition.loaded || definition.fallback || !definition.source_path ||
            henka_assets_get_material_asset_material(asset,&base)!=HENKA_SUCCESS)
            return HENKA_ERROR_INVALID_STATE;
        runtime=!definition.reload_supported;
        if (runtime && (!sandbox3d_scene_runtime_material_path(definition.source_path) ||
            !sandbox3d_native_basic_material(assets,&base))) return HENKA_ERROR_INVALID_STATE;
    }
    if (material.base_color_texture)
    {
        henka_asset_metadata metadata={0};
        if (henka_assets_get_texture_metadata(assets,material.base_color_texture,&metadata)!=HENKA_SUCCESS ||
            !metadata.source_path || !metadata.loaded || metadata.fallback) return HENKA_ERROR_ASSET_SOURCE;
        if (sandbox3d_is_paint_path(metadata.source_path))
        {
            const void* bytes=NULL;size_t size=0U;
            if (!asset || (!runtime && !sandbox3d_scene_metadata_is_native_material(definition.source_path)) ||
                !sandbox3d_native_basic_material(assets,&base)) return HENKA_ERROR_INVALID_STATE;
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
    if (runtime)
    {
        if (strlen(definition.source_path)>=identity_bytes) return HENKA_ERROR_LIMIT;
        henka_result r=henka_assets_encode_native_material_settings(assets,&base,out_definition);
        if (r!=HENKA_SUCCESS) return r;
        memcpy(identity,definition.source_path,strlen(definition.source_path)+1U);
    }
    *out_applied=applied;
    if (applied) *out_tile=applied_tile;
    return HENKA_SUCCESS;
}

/* Existing runtime definitions are reused only after exact canonical base
 * equality, including reloadable texture descriptors. A collision or corrupt
 * checkpoint never mutates the cached definition. */
static inline henka_result sandbox3d_restore_scene_material_definition(
    henka_asset_manager* assets,const char* root,const sandbox3d_native_scene_metadata* decoded,const henka_material* base_template)
{
    if (!assets || !decoded || !decoded->definition || !base_template) return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_material_asset* cached=NULL;
    henka_material base={0};
    henka_result r=henka_assets_get_material_asset_for_path(assets,decoded->definition_identity,&cached);
    const bool existed=r==HENKA_SUCCESS;
    if (existed)
    {
        henka_asset_metadata meta={0};
        r=henka_assets_get_material_metadata(assets,cached,&meta);
        if (r==HENKA_SUCCESS && (meta.reload_supported || !meta.loaded || meta.fallback)) r=HENKA_ERROR_ASSET_SOURCE;
        if (r==HENKA_SUCCESS) r=henka_assets_get_material_asset_material(cached,&base);
        if (r==HENKA_SUCCESS && !sandbox3d_native_basic_material(assets,&base)) r=HENKA_ERROR_ASSET_SOURCE;
        if (r==HENKA_SUCCESS)
            r=henka_assets_validate_project_material_texture_sources(assets,root,&base);
    }
    else if (r==HENKA_ERROR_UNKNOWN)
        r=henka_assets_decode_native_material_settings_in_root(assets,root,decoded->definition,base_template,&base);
    henka_settings* canonical=NULL;
    if (r==HENKA_SUCCESS) r=henka_assets_encode_native_material_settings(assets,&base,&canonical);
    if (r==HENKA_SUCCESS && !henka_settings_equal(canonical,decoded->definition)) r=HENKA_ERROR_ASSET_SOURCE;
    henka_settings_destroy(canonical);
    if (r==HENKA_SUCCESS && !existed)
    {
        henka_material_asset* adopted=NULL;
        r=henka_assets_adopt_runtime_material(assets,decoded->definition_identity,&base,&adopted);
    }
    return r;
}
#endif
