#include <henka/tilemap2d.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"line %d: %s\n",__LINE__,#x); return 1; } } while (0)
#define OK(x) CHECK((x) == HENKA_SUCCESS)
int main(void)
{
    henka_tilemap2d map;
    henka_tilemap2d_chunk storage[16], saved[16];
    henka_tilemap2d_cell cells[16];
    henka_tile2d_id id;
    uint8_t mask;
    size_t count;
    int32_t x,y;
    OK(henka_tilemap2d_init(&map,storage,16));
    OK(henka_tilemap2d_fill(&map,(henka_tilemap2d_rect){-1,-1,3,3},11));
    CHECK(henka_tilemap2d_chunk_count(&map) == 4);
    OK(henka_tilemap2d_neighbor_mask(&map,0,0,&mask)); CHECK(mask == 255);
    OK(henka_tilemap2d_set(&map,0,1,22));
    OK(henka_tilemap2d_neighbor_mask(&map,0,0,&mask)); CHECK(mask == 110);
    OK(henka_tilemap2d_get(&map,-1,-1,&id)); CHECK(id == 11);
    OK(henka_tilemap2d_query(&map,(henka_tilemap2d_rect){-1,-1,3,3},NULL,0,&count)); CHECK(count == 9);
    memset(cells,0,sizeof(cells));
    CHECK(henka_tilemap2d_query(&map,(henka_tilemap2d_rect){-1,-1,3,3},cells,8,&count) == HENKA_ERROR_LIMIT);
    CHECK(count == 9 && cells[0].tile == 0);
    OK(henka_tilemap2d_query(&map,(henka_tilemap2d_rect){-1,-1,3,3},cells,16,&count));
    for (size_t i=0; i<count; ++i)
    {
        CHECK(cells[i].x == (int32_t)(i%3)-1 && cells[i].y == (int32_t)(i/3)-1);
        CHECK(cells[i].tile == (i==7 ? 22U : 11U));
    }
    memcpy(saved,storage,sizeof(storage));
    CHECK(henka_tilemap2d_fill(&map,(henka_tilemap2d_rect){-32,-32,96,96},33) == HENKA_ERROR_LIMIT);
    CHECK(map.count == 4 && memcmp(saved,storage,sizeof(storage)) == 0);
    CHECK(henka_tilemap2d_fill(&map,(henka_tilemap2d_rect){1000000,0,2,1},1) == HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(saved,storage,sizeof(storage)) == 0);
    OK(henka_tilemap2d_fill(&map,(henka_tilemap2d_rect){-1,-1,3,3},0)); CHECK(map.count == 0);
    OK(henka_tilemap2d_world_to_cell((henka_vec2){-0.001f,3},(henka_vec2){0,1},(henka_vec2){1,2},&x,&y));
    CHECK(x == -1 && y == 1);
    CHECK(henka_tilemap2d_world_to_cell((henka_vec2){NAN,0},(henka_vec2){0,0},(henka_vec2){1,1},&x,&y) == HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(x == -1 && y == 1);
    {
        /* Preserve every original assertion, with individual failure
         * reporting and a single cleanup path. */
        const size_t capacity = 257U;
        const henka_tilemap2d_rect region = {-128,-128,256,256};
        henka_tilemap2d_chunk* large = calloc(capacity,sizeof(*large));
        int failed = 0;
        CHECK(large != NULL);
#define LARGE_CHECK(expr) do { if (!(expr)) { fprintf(stderr,"line %d: %s (chunks=%zu)\n",__LINE__,#expr,map.count); failed = 1; goto large_done; } } while (0)
        LARGE_CHECK(henka_tilemap2d_init(&map,large,capacity) == HENKA_SUCCESS);
        {
            const henka_result fill_result = henka_tilemap2d_fill(&map,region,42);
            if (fill_result != HENKA_SUCCESS)
                fprintf(stderr,"initial fill result=%d rect=(%d,%d,%u,%u) capacity=%zu\n",
                    (int)fill_result,(int)region.x,(int)region.y,(unsigned int)region.width,
                    (unsigned int)region.height,map.capacity);
            LARGE_CHECK(fill_result == HENKA_SUCCESS);
        }
        LARGE_CHECK(map.count == 256U);
        LARGE_CHECK(henka_tilemap2d_query(&map,region,NULL,0,&count) == HENKA_SUCCESS);
        LARGE_CHECK(count == 65536U);
        LARGE_CHECK(henka_tilemap2d_neighbor_mask(&map,-16,-16,&mask) == HENKA_SUCCESS);
        LARGE_CHECK(mask == 255U);
        LARGE_CHECK(henka_tilemap2d_set(&map,999999,-999999,9) == HENKA_SUCCESS);
        LARGE_CHECK(map.count == 257U);
        LARGE_CHECK(henka_tilemap2d_set(&map,999999,999999,9) == HENKA_ERROR_LIMIT);
        LARGE_CHECK(map.count == 257U);
        LARGE_CHECK(henka_tilemap2d_fill(&map,region,0) == HENKA_SUCCESS);
        LARGE_CHECK(map.count == 1U);
        LARGE_CHECK(henka_tilemap2d_get(&map,999999,-999999,&id) == HENKA_SUCCESS);
        LARGE_CHECK(id == 9U);
        /* Same maximum area at positive coordinates; exact chunk capacity
         * and one-chunk-short failure must have independent outcomes. */
        {
            const henka_tilemap2d_rect positive = {0,0,256,256};
            const henka_tilemap2d_rect oversize = {0,0,257,256};
            LARGE_CHECK(henka_tilemap2d_init(&map,large,255U) == HENKA_SUCCESS);
            LARGE_CHECK(henka_tilemap2d_fill(&map,positive,42) == HENKA_ERROR_LIMIT);
            LARGE_CHECK(map.count == 0U);
            LARGE_CHECK(henka_tilemap2d_init(&map,large,256U) == HENKA_SUCCESS);
            LARGE_CHECK(henka_tilemap2d_fill(&map,oversize,42) == HENKA_ERROR_INVALID_ARGUMENT);
            LARGE_CHECK(map.count == 0U);
            LARGE_CHECK(henka_tilemap2d_fill(&map,positive,42) == HENKA_SUCCESS);
            LARGE_CHECK(map.count == 256U);
            LARGE_CHECK(henka_tilemap2d_fill(&map,positive,43) == HENKA_SUCCESS);
            LARGE_CHECK(map.count == 256U);
            LARGE_CHECK(henka_tilemap2d_get(&map,255,255,&id) == HENKA_SUCCESS && id == 43U);
            LARGE_CHECK(henka_tilemap2d_query(&map,positive,NULL,0,&count) == HENKA_SUCCESS);
            LARGE_CHECK(count == 65536U);
        }
large_done:
        free(large);
#undef LARGE_CHECK
        CHECK(failed == 0);
    }
    {
        /* Mixed chunk interiors, partial edge erase and overwrite must
         * match the single-cell reference path. */
        henka_tilemap2d reference;
        henka_tilemap2d_chunk reference_storage[16];
        const henka_tilemap2d_rect region = {-17,-17,34,34};
        const henka_tilemap2d_rect hole = {-16,-2,32,4};
        OK(henka_tilemap2d_init(&map,storage,16));
        OK(henka_tilemap2d_init(&reference,reference_storage,16));
        OK(henka_tilemap2d_fill(&map,region,42));
        for (int32_t j=-17;j<=16;++j)
            for (int32_t i=-17;i<=16;++i)
                OK(henka_tilemap2d_set(&reference,i,j,42));
        OK(henka_tilemap2d_fill(&map,hole,0));
        for (int32_t j=-2;j<=1;++j)
            for (int32_t i=-16;i<=15;++i)
                OK(henka_tilemap2d_set(&reference,i,j,0));
        OK(henka_tilemap2d_fill(&map,(henka_tilemap2d_rect){-1,-1,2,2},99));
        for (int32_t j=-1;j<=0;++j)
            for (int32_t i=-1;i<=0;++i)
                OK(henka_tilemap2d_set(&reference,i,j,99));
        CHECK(map.count == reference.count);
        for (size_t i=0;i<map.count;++i)
        {
            CHECK(map.chunks[i].x == reference.chunks[i].x);
            CHECK(map.chunks[i].y == reference.chunks[i].y);
            CHECK(map.chunks[i].occupied == reference.chunks[i].occupied);
            CHECK(memcmp(map.chunks[i].tiles,reference.chunks[i].tiles,sizeof(map.chunks[i].tiles)) == 0);
        }
    }

    {
        henka_tilemap2d restored, limited;
        henka_tilemap2d_chunk restored_storage[4], limited_storage[1];
        uint8_t bytes[128], copy[128], corrupt[128];
        size_t length, length2;
        OK(henka_tilemap2d_init(&map,storage,16));
        OK(henka_tilemap2d_set(&map,16,16,UINT64_MAX));
        OK(henka_tilemap2d_set(&map,-16,-16,7));
        OK(henka_tilemap2d_set(&map,-15,-16,8));
        OK(henka_tilemap2d_set(&map,0,-16,9));
        OK(henka_tilemap2d_encode(&map,NULL,0,&length));
        CHECK(length == 76U);
        memset(bytes,0xa5,sizeof(bytes));
        CHECK(henka_tilemap2d_encode(&map,bytes,length-1,&length2) == HENKA_ERROR_LIMIT);
        CHECK(length2 == length);
        for (size_t i=0; i<sizeof(bytes); ++i) CHECK(bytes[i] == 0xa5);
        OK(henka_tilemap2d_encode(&map,bytes,sizeof(bytes),&length));
        CHECK(memcmp(bytes,"H2TM",4) == 0 && bytes[4] == 1 && bytes[8] == 4);
        OK(henka_tilemap2d_init(&restored,restored_storage,4));
        OK(henka_tilemap2d_set(&restored,100,100,42));
        OK(henka_tilemap2d_decode(&restored,bytes,length));
        CHECK(restored.count == 3);
        OK(henka_tilemap2d_get(&restored,16,16,&id)); CHECK(id == UINT64_MAX);
        OK(henka_tilemap2d_get(&restored,100,100,&id)); CHECK(id == 0);
        OK(henka_tilemap2d_encode(&restored,copy,sizeof(copy),&length2));
        CHECK(length2 == length && memcmp(bytes,copy,length) == 0);

        /* Every truncated prefix, trailing data and malformed record fail
         * without changing the existing layer. */
        for (size_t i=0; i<length; ++i)
            CHECK(henka_tilemap2d_decode(&restored,bytes,i) == HENKA_ERROR_INVALID_ARGUMENT);
        CHECK(henka_tilemap2d_decode(&restored,bytes,length+1) == HENKA_ERROR_INVALID_ARGUMENT);
        memcpy(corrupt,bytes,length); corrupt[4] = 2;
        CHECK(henka_tilemap2d_decode(&restored,corrupt,length) == HENKA_ERROR_INVALID_ARGUMENT);
        memcpy(corrupt,bytes,length); memset(corrupt+12,255,4);
        CHECK(henka_tilemap2d_decode(&restored,corrupt,length) == HENKA_ERROR_INVALID_ARGUMENT);
        memcpy(corrupt,bytes,length); memset(corrupt+20,0,8);
        CHECK(henka_tilemap2d_decode(&restored,corrupt,length) == HENKA_ERROR_INVALID_ARGUMENT);
        memcpy(corrupt,bytes,length); memcpy(corrupt+28,corrupt+12,16);
        CHECK(henka_tilemap2d_decode(&restored,corrupt,length) == HENKA_ERROR_INVALID_ARGUMENT);
        memcpy(corrupt,bytes,length); memcpy(corrupt+12,bytes+60,16);
        CHECK(henka_tilemap2d_decode(&restored,corrupt,length) == HENKA_ERROR_INVALID_ARGUMENT);
        OK(henka_tilemap2d_encode(&restored,copy,sizeof(copy),&length2));
        CHECK(length2 == length && memcmp(bytes,copy,length) == 0);
        OK(henka_tilemap2d_init(&limited,limited_storage,1));
        OK(henka_tilemap2d_set(&limited,2,2,99));
        CHECK(henka_tilemap2d_decode(&limited,bytes,length) == HENKA_ERROR_LIMIT);
        OK(henka_tilemap2d_get(&limited,2,2,&id)); CHECK(id == 99 && limited.count == 1);
        OK(henka_tilemap2d_init(&map,storage,16));
        OK(henka_tilemap2d_encode(&map,bytes,sizeof(bytes),&length)); CHECK(length == 12);
        OK(henka_tilemap2d_decode(&restored,bytes,length)); CHECK(restored.count == 0);
    }

    {
        const henka_tilemap2d_definition defs[] = {
            {11,{32,16,0,0,16,16,16.0f,{0.5f,0.5f},false,false,false},7,0,1,false,false},
            {22,{32,16,16,0,16,16,16.0f,{0.5f,0.5f},false,false,false},7,0,2,true,false},
            {33,{32,16,0,0,16,16,16.0f,{0.5f,0.5f},false,false,false},7,0,0,false,false}
        };
        const henka_tilemap2d_layout layout = {{0,0},{2,2},1};
        const henka_tilemap2d_rect rect = {-1,0,3,1};
        henka_sprite2d_item items[3], before[3];
        henka_physics2d_box boxes[3], prior[3];
        henka_physics2d_motion motion;
        size_t sprites, obstacles;
        OK(henka_tilemap2d_init(&map,storage,16));
        OK(henka_tilemap2d_set(&map,-1,0,11));
        OK(henka_tilemap2d_set(&map,0,0,22));
        OK(henka_tilemap2d_set(&map,1,0,33));
        memset(items,0,sizeof(items)); memcpy(before,items,sizeof(items));
        CHECK(henka_tilemap2d_build_sprites(&map,rect,defs,3,layout,0,3,4,items,2,&sprites) == HENKA_ERROR_LIMIT);
        CHECK(sprites == 3 && memcmp(items,before,sizeof(items)) == 0);
        OK(henka_tilemap2d_build_sprites(&map,rect,defs,3,layout,0,3,4,items,3,&sprites));
        CHECK(sprites == 3 && items[0].world.position.x == -1.0f &&
            items[1].world.position.x == 1.0f && items[0].world.scale.x == 2.0f &&
            items[0].layer == 3 && items[0].order == 4 && items[1].region.x == 16);
        memset(boxes,0,sizeof(boxes)); memcpy(prior,boxes,sizeof(boxes));
        CHECK(henka_tilemap2d_build_collision(&map,rect,defs,3,layout,boxes,1,&obstacles) == HENKA_ERROR_LIMIT);
        CHECK(obstacles == 2 && memcmp(boxes,prior,sizeof(boxes)) == 0);
        OK(henka_tilemap2d_build_collision(&map,rect,defs,3,layout,boxes,3,&obstacles));
        CHECK(obstacles == 2 && boxes[0].id == items[0].entity_id &&
            boxes[1].id == items[1].entity_id && boxes[1].trigger && boxes[1].layer == 2);
        OK(henka_physics2d_move_box(boxes,obstacles,(henka_vec2){-1,5},
            (henka_vec2){0.25f,0.25f},(henka_vec2){0,-10},1,false,&motion));
        CHECK(motion.grounded && motion.ground_id == boxes[0].id && motion.position.y == 2.25f);
        OK(henka_tilemap2d_build_sprites(&map,(henka_tilemap2d_rect){0,0,1,1},
            defs,3,layout,0,3,4,items,3,&sprites));
        CHECK(sprites == 1 && items[0].entity_id == boxes[1].id);
        memcpy(before,items,sizeof(items)); memcpy(prior,boxes,sizeof(boxes));
        OK(henka_tilemap2d_validate_definitions(&map,defs,3));
        CHECK(henka_tilemap2d_validate_definitions(&map,defs,2)==HENKA_ERROR_ASSET_SOURCE);
        OK(henka_tilemap2d_set(&map,1,0,44));
        CHECK(henka_tilemap2d_validate_definitions(&map,defs,3)==HENKA_ERROR_ASSET_SOURCE);
        CHECK(henka_tilemap2d_build_sprites(&map,rect,defs,3,layout,0,3,4,items,3,&sprites) == HENKA_ERROR_ASSET_SOURCE);
        CHECK(henka_tilemap2d_build_collision(&map,rect,defs,3,layout,boxes,3,&obstacles) == HENKA_ERROR_ASSET_SOURCE);
        CHECK(memcmp(items,before,sizeof(items)) == 0 && memcmp(boxes,prior,sizeof(boxes)) == 0);
    }

    {
        henka_tilemap2d_chunk single[1];
        const henka_tilemap2d_edit move[] = {{-1,0,7,0},{0,0,0,9}};
        const henka_tilemap2d_edit duplicate[] = {{-1,0,7,8},{-1,0,7,9}};
        const henka_tilemap2d_edit over[] = {{0,0,0,9}};
        OK(henka_tilemap2d_init(&map,single,1));
        OK(henka_tilemap2d_set(&map,-1,0,7));
        CHECK(henka_tilemap2d_apply_edits(&map,duplicate,2,false) == HENKA_ERROR_INVALID_ARGUMENT);
        CHECK(henka_tilemap2d_apply_edits(&map,over,1,false) == HENKA_ERROR_LIMIT);
        OK(henka_tilemap2d_get(&map,-1,0,&id)); CHECK(id == 7 && map.count == 1);
        OK(henka_tilemap2d_apply_edits(&map,move,2,false));
        OK(henka_tilemap2d_get(&map,0,0,&id)); CHECK(id == 9 && map.count == 1);
        CHECK(henka_tilemap2d_apply_edits(&map,move,2,false) == HENKA_ERROR_INVALID_STATE);
        OK(henka_tilemap2d_apply_edits(&map,move,2,true));
        OK(henka_tilemap2d_get(&map,-1,0,&id)); CHECK(id == 7 && map.count == 1);
        OK(henka_tilemap2d_get(&map,0,0,&id)); CHECK(id == 0);
    }
    {
        const henka_tilemap2d_rule rules[] = {
            {7,70,0,0,0,1}, {7,71,2,1,5,1}, {7,72,2,1,5,3}, {7,73,3,0,10,1}
        };
        const henka_tilemap2d_rule invalid = {7,71,1,1,0,1};
        size_t a = 0, b = 0;
        OK(henka_tilemap2d_init(&map,storage,16));
        OK(henka_tilemap2d_set(&map,-1,0,7));
        OK(henka_tilemap2d_resolve_variant(&map,-1,0,rules,4,0,&id)); CHECK(id == 70);
        OK(henka_tilemap2d_set(&map,0,0,7));
        for (uint64_t seed=0; seed<1000; ++seed)
        {
            henka_tile2d_id again;
            OK(henka_tilemap2d_resolve_variant(&map,-1,0,rules,4,seed,&id));
            OK(henka_tilemap2d_resolve_variant(&map,-1,0,rules,4,seed,&again));
            CHECK(id == again && (id == 71 || id == 72));
            if (id == 71) ++a; else ++b;
        }
        CHECK(a > 150 && a < 350 && a+b == 1000);
        OK(henka_tilemap2d_set(&map,-1,1,7));
        OK(henka_tilemap2d_resolve_variant(&map,-1,0,rules,4,0,&id)); CHECK(id == 73);
        CHECK(henka_tilemap2d_resolve_variant(&map,-1,0,&invalid,1,0,&id) == HENKA_ERROR_INVALID_ARGUMENT);
        CHECK(id == 73);
        OK(henka_tilemap2d_resolve_variant(&map,-1,0,NULL,0,0,&id)); CHECK(id == 7);
        OK(henka_tilemap2d_resolve_variant(&map,10,10,rules,4,0,&id)); CHECK(id == 0);
    }

    {
        const henka_tilemap2d_definition defs[] = {
            {7,{32,16,0,0,16,16,16.0f,{0.5f,0.5f},false,false,false},1,0,1,false,false},
            {8,{32,16,16,0,16,16,16.0f,{0.5f,0.5f},false,false,false},1,0,0,false,false}
        };
        const henka_tilemap2d_rule rule = {7,8,2,0,1,1};
        const henka_tilemap2d_rule invalid[] = {{8,7,0,0,0,1},{7,8,0,0,0,1}};
        const henka_tilemap2d_layout layout = {{0,0},{1,1},1};
        const henka_tilemap2d_rect rect = {-1,0,2,1};
        henka_sprite2d_item items[2], saved_items[2];
        henka_sprite2d_draw draws[2];
        henka_sprite2d_batch batches[2];
        henka_physics2d_box boxes[2];
        henka_camera camera = {0};
        const henka_camera2d_viewport viewport = {640,480};
        size_t n, b, d;
        OK(henka_tilemap2d_init(&map,storage,16));
        OK(henka_tilemap2d_set(&map,-1,0,7));
        OK(henka_tilemap2d_set(&map,0,0,7));
        OK(henka_tilemap2d_build_terrain_sprites(&map,rect,defs,2,&rule,1,10,layout,0,0,0,items,2,&n));
        CHECK(n == 2 && items[0].region.x == 16 && items[1].region.x == 0);
        OK(henka_tilemap2d_build_collision(&map,rect,defs,2,layout,boxes,2,&b));
        CHECK(b == 2 && boxes[0].id == items[0].entity_id);
        camera.position.z = 10.0f; camera.near_plane = 0.1f; camera.far_plane = 100.0f;
        camera.movement_speed = 5.0f; camera.fast_movement_multiplier = 2.0f;
        OK(henka_camera2d_configure(&camera,viewport,(henka_vec2){0,0},4));
        OK(henka_sprite2d_prepare(&camera,viewport,items,n,draws,batches,2,&d,&b));
        CHECK(d == 2 && b == 1 && draws[0].vertices[0].uv.x == 0.5f);
        memcpy(saved_items,items,sizeof(items));
        CHECK(henka_tilemap2d_build_terrain_sprites(&map,rect,defs,1,&rule,1,10,layout,0,0,0,items,2,&n) == HENKA_ERROR_ASSET_SOURCE);
        CHECK(henka_tilemap2d_build_terrain_sprites(&map,rect,defs,2,invalid,2,10,layout,0,0,0,items,2,&n) == HENKA_ERROR_INVALID_ARGUMENT);
        CHECK(memcmp(saved_items,items,sizeof(items)) == 0);
        OK(henka_tilemap2d_get(&map,-1,0,&id)); CHECK(id == 7);
    }
    puts("Sparse tilemap, transactional editing, adjacency and 65536-cell fixture passed");
    return 0;
}
