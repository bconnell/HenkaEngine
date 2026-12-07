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
        /* 256*256 occupied cells, 256 chunks. A distant edit stays sparse. */
        const size_t capacity = 257U;
        henka_tilemap2d_chunk* large = calloc(capacity,sizeof(*large));
        bool pass = large != NULL;
        if (pass)
        {
            pass = henka_tilemap2d_init(&map,large,capacity) == HENKA_SUCCESS &&
                henka_tilemap2d_fill(&map,(henka_tilemap2d_rect){-128,-128,256,256},42) == HENKA_SUCCESS && map.count == 256 &&
                henka_tilemap2d_query(&map,(henka_tilemap2d_rect){-128,-128,256,256},NULL,0,&count) == HENKA_SUCCESS && count == 65536 &&
                henka_tilemap2d_neighbor_mask(&map,-16,-16,&mask) == HENKA_SUCCESS && mask == 255 &&
                henka_tilemap2d_set(&map,999999,-999999,9) == HENKA_SUCCESS && map.count == 257 &&
                henka_tilemap2d_set(&map,999999,999999,9) == HENKA_ERROR_LIMIT && map.count == 257 &&
                henka_tilemap2d_fill(&map,(henka_tilemap2d_rect){-128,-128,256,256},0) == HENKA_SUCCESS && map.count == 1 &&
                henka_tilemap2d_get(&map,999999,-999999,&id) == HENKA_SUCCESS && id == 9;
        }
        free(large); CHECK(pass);
    }
    puts("Sparse tilemap, transactional editing, adjacency and 65536-cell fixture passed");
    return 0;
}
