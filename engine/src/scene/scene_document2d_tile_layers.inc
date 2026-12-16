/* Scene Document owns layer identity; H2TM owns cells. Temporary decoded
 * chunks/definitions are released after an immutable presentation snapshot. */
#define DOCUMENT2D_TILE_SIDE (UINT64_C(2)*HENKA_TILEMAP2D_COORD_LIMIT+UINT64_C(1))
#define DOCUMENT2D_TILE_SPAN (DOCUMENT2D_TILE_SIDE*DOCUMENT2D_TILE_SIDE)
/* Keep the top span reserved for the legacy preview-only layer. */
#define DOCUMENT2D_TILE_BASE (UINT64_MAX-DOCUMENT2D_TILE_SPAN*(HENKA_SCENE_DOCUMENT2D_MAX_TILE_LAYERS+1U)+1U)

static henka_result append_document_layer(henka_scene_document2d* p,const henka_scene_document_object* object,
    const char* root)
{
    const henka_scene_document_tilemap2d* layer=&object->tilemap2d;
    henka_tilemap2d_loaded* loaded_map=NULL;
    const henka_tilemap2d* map=NULL;
    henka_tilemap2d_definition* definitions=NULL;
    henka_tileset2d_loaded* loaded=NULL;
    const henka_tileset2d_asset* tileset=NULL;
    henka_result r=henka_tilemap2d_open(root,layer->layer_path,&loaded_map);
    if (r!=HENKA_SUCCESS) goto cleanup;
    map=henka_tilemap2d_view(loaded_map);
    henka_texture_descriptor descriptor=henka_texture_descriptor_default_color();
    descriptor.min_filter=descriptor.mag_filter=HENKA_TEXTURE_FILTER_NEAREST;
    henka_texture* atlas=NULL;
    henka_texture_info info={0};
    r=henka_assets_load_texture_with_descriptor(p->assets,layer->atlas_path,&descriptor,&atlas);
    if (r==HENKA_SUCCESS) r=henka_texture_get_info(atlas,&info);
    if (r!=HENKA_SUCCESS) goto cleanup;
    if (info.width<=0 || info.height<=0 || info.fallback_alias ||
        (uint32_t)info.width!=layer->texture_width || (uint32_t)info.height!=layer->texture_height)
    {r=HENKA_ERROR_ASSET_SOURCE;goto cleanup;}
    const henka_tilemap2d_atlas_grid grid={layer->texture_width,layer->texture_height,0,0,
        layer->tile_width,layer->tile_height,layer->texture_width/layer->tile_width,
        layer->texture_height/layer->tile_height,0,0,16.0f,descriptor.vertical_flip};
    if (layer->tileset_path[0])
    {
        r=henka_tileset2d_open(root,layer->tileset_path,&loaded);
        if (r!=HENKA_SUCCESS) goto cleanup;
        tileset=henka_tileset2d_view(loaded);
    }
    size_t definition_count=0U;
    r=tileset?henka_tileset2d_asset_definitions(tileset,&grid,1U,NULL,0U,&definition_count):
        henka_tilemap2d_grid_definitions(&grid,1U,NULL,0U,&definition_count);
    if (r!=HENKA_SUCCESS) goto cleanup;
    definitions=henka_calloc(definition_count,sizeof(*definitions));
    if (!definitions) {r=HENKA_ERROR_OUT_OF_MEMORY;goto cleanup;}
    uint64_t key=(uint64_t)p->texture_count+1U;
    size_t existing=0U;
    while (existing<p->texture_count && p->textures[existing].texture!=atlas) ++existing;
    if (existing<p->texture_count) key=p->textures[existing].key;
    r=tileset?henka_tileset2d_asset_definitions(tileset,&grid,key,definitions,definition_count,&definition_count):
        henka_tilemap2d_grid_definitions(&grid,key,definitions,definition_count,&definition_count);
    henka_sprite2d_texture_binding binding={0};
    if (r==HENKA_SUCCESS) r=henka_assets_resolve_sprite2d_atlas(p->assets,layer->atlas_path,
        &descriptor,&definitions[0].region,key,&binding);
    if (r!=HENKA_SUCCESS) goto cleanup;
    if (binding.texture!=atlas) {r=HENKA_ERROR_INVALID_STATE;goto cleanup;}
    henka_scene2d_transform planar;
    r=henka_scene2d_transform_decode(&object->transform,&planar);
    if (r!=HENKA_SUCCESS) goto cleanup;
    const uint64_t base=DOCUMENT2D_TILE_BASE+DOCUMENT2D_TILE_SPAN*p->layer_count;
    const henka_tilemap2d_layout layout={planar.position,planar.scale,base};
    const henka_tilemap2d_rule* rules=tileset?tileset->rules:NULL;
    const size_t rule_count=tileset?tileset->header.rule_count:0U;
    const uint64_t seed=tileset?tileset->header.seed:0U;
    size_t count=0U;
    r=henka_tilemap2d_build_all_terrain_sprites(map,definitions,definition_count,rules,rule_count,seed,layout,planar.depth,
        layer->layer,layer->order,NULL,0,&count);
    if (r!=HENKA_SUCCESS) goto cleanup;
    if (count>HENKA_SCENE_DOCUMENT2D_MAX_TILE_DRAWS-p->tile_count)
    {r=HENKA_ERROR_LIMIT;goto cleanup;}
    if (count)
    {
        size_t capacity;
        if (!henka_checked_capacity(p->tile_capacity,p->tile_count+count,1U,
            HENKA_SCENE_DOCUMENT2D_MAX_TILE_DRAWS,&capacity))
        {r=HENKA_ERROR_LIMIT;goto cleanup;}
        if (capacity!=p->tile_capacity)
        {
            henka_sprite2d_item* next=henka_realloc(p->tile_items,capacity*sizeof(*next));
            if (!next) {r=HENKA_ERROR_OUT_OF_MEMORY;goto cleanup;}
            p->tile_items=next;p->tile_capacity=capacity;
        }
        r=henka_tilemap2d_build_all_terrain_sprites(map,definitions,definition_count,rules,rule_count,seed,layout,planar.depth,
            layer->layer,layer->order,p->tile_items+p->tile_count,count,&count);
        if (r!=HENKA_SUCCESS) goto cleanup;
        if (!object->visible || !object->renderer.enabled)
            for (size_t i=0U;i<count;++i) p->tile_items[p->tile_count+i].visible=false;
    }
    if (tileset && tileset->header.collision_count)
    {
        size_t boxes=0U;
        r=henka_tilemap2d_build_all_collision(map,definitions,definition_count,layout,NULL,0U,&boxes);
        if (r!=HENKA_SUCCESS) goto cleanup;
        if (boxes>HENKA_PHYSICS2D_MAX_OBSTACLES-p->tile_box_count)
        {r=HENKA_ERROR_LIMIT;goto cleanup;}
        if (boxes)
        {
            size_t capacity;
            if (!henka_checked_capacity(p->tile_box_capacity,p->tile_box_count+boxes,1U,
                HENKA_PHYSICS2D_MAX_OBSTACLES,&capacity))
            {r=HENKA_ERROR_LIMIT;goto cleanup;}
            if (capacity!=p->tile_box_capacity)
            {
                henka_physics2d_box* next=henka_realloc(p->tile_boxes,capacity*sizeof(*next));
                if (!next) {r=HENKA_ERROR_OUT_OF_MEMORY;goto cleanup;}
                p->tile_boxes=next;p->tile_box_capacity=capacity;
            }
            r=henka_tilemap2d_build_all_collision(map,definitions,definition_count,layout,
                p->tile_boxes+p->tile_box_count,boxes,&boxes);
            if (r!=HENKA_SUCCESS) goto cleanup;
            p->tile_box_count+=boxes;
        }
    }
    if (existing==p->texture_count) p->textures[p->texture_count++]=binding;
    p->layers[p->layer_count++]=(document2d_layer){object->id,base,p->tile_count,count};
    p->tile_count+=count;
cleanup:
    henka_tileset2d_close(loaded);
    henka_free(definitions);henka_tilemap2d_close(loaded_map);
    return r;
}
