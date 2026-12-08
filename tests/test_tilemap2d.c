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
    puts("Sparse tilemap, transactional editing, adjacency and 65536-cell fixture passed");
    return 0;
}
