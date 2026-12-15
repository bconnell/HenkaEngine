/* Whole-layer projection visits allocated chunks, not the bounding rectangle. */
henka_result henka_tilemap2d_build_all_terrain_sprites(const henka_tilemap2d* map,
    const henka_tilemap2d_definition* defs, size_t definition_count,
    const henka_tilemap2d_rule* rules,size_t rule_count,uint64_t seed,
    henka_tilemap2d_layout layout, float depth, int32_t layer, int32_t order,
    henka_sprite2d_item* items, size_t capacity, size_t* out_count)
{
    if (!valid_map(map) || !layout_valid(layout) || !definitions_valid(defs,definition_count) ||
        !terrain_groups_valid(rules,rule_count) || !isfinite(depth) || fabsf(depth)>1000000.0f || !out_count ||
        (!items && capacity) || capacity>HENKA_SPRITE2D_MAX_DRAWS)
        return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0U;i<rule_count;++i)
        if (!find_definition(defs,definition_count,rules[i].terrain) ||
            !find_definition(defs,definition_count,rules[i].variant)) return HENKA_ERROR_ASSET_SOURCE;
    for (unsigned int pass=0U;pass<2U;++pass)
    {
        size_t count=0U;
        for (size_t i=0U;i<map->count;++i)
        {
            const henka_tilemap2d_chunk* chunk=&map->chunks[i];
            for (size_t slot=0U;slot<HENKA_TILEMAP2D_CHUNK_CELLS;++slot)
            {
                const henka_tile2d_id tile=chunk->tiles[slot];
                if (!tile) continue;
                const int64_t x=(int64_t)chunk->x*HENKA_TILEMAP2D_CHUNK_SIDE+(int64_t)(slot%HENKA_TILEMAP2D_CHUNK_SIDE);
                const int64_t y=(int64_t)chunk->y*HENKA_TILEMAP2D_CHUNK_SIDE+(int64_t)(slot/HENKA_TILEMAP2D_CHUNK_SIDE);
                if (x < -HENKA_TILEMAP2D_COORD_LIMIT || x > HENKA_TILEMAP2D_COORD_LIMIT ||
                    y < -HENKA_TILEMAP2D_COORD_LIMIT || y > HENKA_TILEMAP2D_COORD_LIMIT)
                    return HENKA_ERROR_INVALID_ARGUMENT;
                if (!find_definition(defs,definition_count,tile)) return HENKA_ERROR_ASSET_SOURCE;
                henka_tile2d_id variant;
                henka_result result=visual_tile(map,(int32_t)x,(int32_t)y,tile,rules,rule_count,seed,&variant);
                if (result!=HENKA_SUCCESS) return result;
                const henka_tilemap2d_definition* def=find_definition(defs,definition_count,variant);
                if (!def) return HENKA_ERROR_ASSET_SOURCE;
                henka_sprite2d_item item;
                const henka_result r=tile_sprite(def,layout,(int32_t)x,(int32_t)y,depth,layer,order,&item);
                if (r!=HENKA_SUCCESS) return r;
                if (pass==1U) items[count]=item;
                ++count;
            }
        }
        if (pass==0U)
        {
            *out_count=count;
            if (count>HENKA_SPRITE2D_MAX_DRAWS) return HENKA_ERROR_LIMIT;
            if (!items) return HENKA_SUCCESS;
            if (capacity<count) return HENKA_ERROR_LIMIT;
        }
    }
    return HENKA_SUCCESS;
}

henka_result henka_tilemap2d_build_all_sprites(const henka_tilemap2d* map,
    const henka_tilemap2d_definition* defs,size_t definition_count,
    henka_tilemap2d_layout layout,float depth,int32_t layer,int32_t order,
    henka_sprite2d_item* items,size_t capacity,size_t* out_count)
{
    return henka_tilemap2d_build_all_terrain_sprites(map,defs,definition_count,NULL,0U,0U,
        layout,depth,layer,order,items,capacity,out_count);
}

henka_result henka_tilemap2d_build_all_collision(const henka_tilemap2d* map,
    const henka_tilemap2d_definition* defs,size_t definition_count,
    henka_tilemap2d_layout layout,henka_physics2d_box* boxes,size_t capacity,size_t* out_count)
{
    if (!valid_map(map) || !layout_valid(layout) || !definitions_valid(defs,definition_count) ||
        !out_count || (!boxes && capacity) || capacity>HENKA_PHYSICS2D_MAX_OBSTACLES)
        return HENKA_ERROR_INVALID_ARGUMENT;
    for (unsigned int pass=0U;pass<2U;++pass)
    {
        size_t count=0U;
        for (size_t i=0U;i<map->count;++i)
        {
            const henka_tilemap2d_chunk* chunk=&map->chunks[i];
            for (size_t slot=0U;slot<HENKA_TILEMAP2D_CHUNK_CELLS;++slot)
            {
                const henka_tile2d_id tile=chunk->tiles[slot];
                if (!tile) continue;
                const int64_t x=(int64_t)chunk->x*HENKA_TILEMAP2D_CHUNK_SIDE+(int64_t)(slot%HENKA_TILEMAP2D_CHUNK_SIDE);
                const int64_t y=(int64_t)chunk->y*HENKA_TILEMAP2D_CHUNK_SIDE+(int64_t)(slot/HENKA_TILEMAP2D_CHUNK_SIDE);
                if (x < -HENKA_TILEMAP2D_COORD_LIMIT || x > HENKA_TILEMAP2D_COORD_LIMIT ||
                    y < -HENKA_TILEMAP2D_COORD_LIMIT || y > HENKA_TILEMAP2D_COORD_LIMIT)
                    return HENKA_ERROR_INVALID_ARGUMENT;
                const henka_tilemap2d_definition* def=find_definition(defs,definition_count,tile);
                if (!def) return HENKA_ERROR_ASSET_SOURCE;
                if (!def->collision_layer) continue;
                henka_physics2d_box box;
                const henka_result result=tile_collision_box(def,layout,(int32_t)x,(int32_t)y,&box);
                if (result!=HENKA_SUCCESS) return result;
                if (pass==1U) boxes[count]=box;
                ++count;
            }
        }
        if (pass==0U)
        {
            *out_count=count;
            if (count>HENKA_PHYSICS2D_MAX_OBSTACLES) return HENKA_ERROR_LIMIT;
            if (!boxes) return HENKA_SUCCESS;
            if (capacity<count) return HENKA_ERROR_LIMIT;
        }
    }
    return HENKA_SUCCESS;
}
