#ifndef HENKA_PREVIEW_TILE_LAYER_H
#define HENKA_PREVIEW_TILE_LAYER_H
#include <henka/tilemap2d_atlas.h>
#include <henka/sprite2d_renderer.h>
#include <henka/memory.h>
#include "preview_options.h"

#define PREVIEW_TILE_CHUNKS 256U
#define PREVIEW_TILE_DRAWS 4096U
#define PREVIEW_TILE_BYTES (12U+PREVIEW_TILE_CHUNKS*HENKA_TILEMAP2D_CHUNK_CELLS*16U)
#define PREVIEW_TILE_ID_SIDE (UINT64_C(2)*HENKA_TILEMAP2D_COORD_LIMIT+UINT64_C(1))
#define PREVIEW_TILE_ID_BASE (UINT64_MAX-(PREVIEW_TILE_ID_SIDE*PREVIEW_TILE_ID_SIDE-1U))

typedef struct preview_tile_layer {
    henka_sprite2d_item* items;
    size_t count;
    henka_sprite2d_texture_binding texture;
} preview_tile_layer;

static void preview_tile_layer_destroy(preview_tile_layer* layer)
{
    henka_free(layer->items);*layer=(preview_tile_layer){0};
}

/* The H2TM file remains the tile authority. Only a bounded immutable
 * presentation snapshot and a borrowed atlas survive this load. */
static henka_result preview_tile_layer_load(henka_asset_manager* assets,const char* root,
    const preview_options* options,preview_tile_layer* out)
{
    if (!options->tile_path) return HENKA_SUCCESS;
    preview_tile_layer next={0};
    henka_tilemap2d_chunk* chunks=henka_calloc(PREVIEW_TILE_CHUNKS,sizeof(*chunks));
    uint8_t* bytes=henka_malloc(PREVIEW_TILE_BYTES);
    henka_tilemap2d_definition* defs=NULL;
    henka_result r=HENKA_ERROR_OUT_OF_MEMORY;
    if (!chunks || !bytes) goto cleanup;
    henka_tilemap2d map;
    r=henka_tilemap2d_init(&map,chunks,PREVIEW_TILE_CHUNKS);
    if (r==HENKA_SUCCESS) r=henka_tilemap2d_load_file(&map,root,options->tile_path,bytes,PREVIEW_TILE_BYTES);
    if (r!=HENKA_SUCCESS) goto cleanup;
    henka_texture_descriptor descriptor=henka_texture_descriptor_default_color();
    descriptor.min_filter=descriptor.mag_filter=HENKA_TEXTURE_FILTER_NEAREST;
    henka_texture* atlas=NULL;
    henka_texture_info info={0};
    r=henka_assets_load_texture_with_descriptor(assets,options->atlas_path,&descriptor,&atlas);
    if (r==HENKA_SUCCESS) r=henka_texture_get_info(atlas,&info);
    if (r!=HENKA_SUCCESS) goto cleanup;
    if (info.width<=0 || info.height<=0 || info.fallback_alias ||
        (uint32_t)info.width%options->tile_width || (uint32_t)info.height%options->tile_height)
    {r=HENKA_ERROR_ASSET_SOURCE;goto cleanup;}
    const henka_tilemap2d_atlas_grid grid={(uint32_t)info.width,(uint32_t)info.height,0,0,
        options->tile_width,options->tile_height,(uint32_t)info.width/options->tile_width,
        (uint32_t)info.height/options->tile_height,0,0,16.0f,descriptor.vertical_flip};
    size_t definition_count=0U;
    r=henka_tilemap2d_grid_definitions(&grid,UINT64_MAX,NULL,0,&definition_count);
    if (r!=HENKA_SUCCESS) goto cleanup;
    defs=henka_calloc(definition_count,sizeof(*defs));
    if (!defs) {r=HENKA_ERROR_OUT_OF_MEMORY;goto cleanup;}
    r=henka_tilemap2d_grid_definitions(&grid,UINT64_MAX,defs,definition_count,&definition_count);
    if (r==HENKA_SUCCESS) r=henka_assets_resolve_sprite2d_atlas(assets,options->atlas_path,&descriptor,
        &defs[0].region,UINT64_MAX,&next.texture);
    const henka_tilemap2d_layout layout={{0,0},{1,1},PREVIEW_TILE_ID_BASE};
    if (r==HENKA_SUCCESS) r=henka_tilemap2d_build_all_sprites(&map,defs,definition_count,layout,
        0,INT32_MIN,INT32_MIN,NULL,0,&next.count);
    if (r!=HENKA_SUCCESS) goto cleanup;
    if (next.count>PREVIEW_TILE_DRAWS) {r=HENKA_ERROR_LIMIT;goto cleanup;}
    if (next.count)
    {
        next.items=henka_calloc(next.count,sizeof(*next.items));
        if (!next.items) {r=HENKA_ERROR_OUT_OF_MEMORY;goto cleanup;}
        r=henka_tilemap2d_build_all_sprites(&map,defs,definition_count,layout,
            0,INT32_MIN,INT32_MIN,next.items,next.count,&next.count);
        if (r!=HENKA_SUCCESS) goto cleanup;
    }
    *out=next;next=(preview_tile_layer){0};
cleanup:
    preview_tile_layer_destroy(&next);
    henka_free(defs);henka_free(bytes);henka_free(chunks);
    return r;
}
#endif
