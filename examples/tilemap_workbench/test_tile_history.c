#include "tile_history.h"
#include <stdio.h>
#include <stdlib.h>
#define CHECK(x) do {if (!(x)) {fprintf(stderr,"line %d: %s\n",__LINE__,#x);goto cleanup;}} while (0)
int main(void)
{
    henka_tilemap2d_chunk chunks[4],one[1];
    henka_tilemap2d map,limited;
    tile_history* h=calloc(1,sizeof(*h));
    henka_tile2d_id value;
    int result=1;
    CHECK(h);
    CHECK(henka_tilemap2d_init(&map,chunks,4)==HENKA_SUCCESS);
    CHECK(henka_tilemap2d_init(&limited,one,1)==HENKA_SUCCESS);
    const henka_tilemap2d_rect across={-8,-8,16,16};
    CHECK(tile_history_paint(h,&limited,across,3)==HENKA_ERROR_LIMIT && h->count==0 && limited.count==0);
    CHECK(tile_history_paint(h,&map,across,3)==HENKA_SUCCESS && h->count==1 && h->records[0].count==256 && map.count==4);
    for (int32_t y=-8;y<8;++y) for (int32_t x=-8;x<8;++x)
        CHECK(henka_tilemap2d_get(&map,x,y,&value)==HENKA_SUCCESS && value==3);
    CHECK(tile_history_paint(h,&map,across,3)==HENKA_SUCCESS && h->count==1);
    tile_history_saved(h); CHECK(!tile_history_dirty(h));
    CHECK(tile_history_paint(h,&map,across,0)==HENKA_SUCCESS && map.count==0 && tile_history_dirty(h));
    CHECK(tile_history_step(h,&map,false)==HENKA_SUCCESS && map.count==4 && !tile_history_dirty(h));
    CHECK(tile_history_step(h,&map,true)==HENKA_SUCCESS && map.count==0 && tile_history_dirty(h));
    CHECK(tile_history_step(h,&map,false)==HENKA_SUCCESS && map.count==4);
    CHECK(tile_history_paint(h,&map,(henka_tilemap2d_rect){0,0,1,1},7)==HENKA_SUCCESS && h->count==2 && h->revision==3);
    CHECK(tile_history_step(h,&map,true)==HENKA_ERROR_INVALID_STATE);
    CHECK(henka_tilemap2d_set(&map,0,0,8)==HENKA_SUCCESS);
    CHECK(tile_history_step(h,&map,false)==HENKA_ERROR_INVALID_STATE && h->revision==3 && h->cursor==2);
    CHECK(henka_tilemap2d_set(&map,0,0,7)==HENKA_SUCCESS);
    CHECK(tile_history_step(h,&map,false)==HENKA_SUCCESS);
    CHECK(henka_tilemap2d_get(&map,0,0,&value)==HENKA_SUCCESS && value==3);
    for (uint64_t i=1;i<=40;++i)
        CHECK(tile_history_paint(h,&map,(henka_tilemap2d_rect){0,0,1,1},100+i)==HENKA_SUCCESS);
    CHECK(h->count==TILE_HISTORY_CAPACITY && h->cursor==TILE_HISTORY_CAPACITY);
    for (size_t i=0;i<TILE_HISTORY_CAPACITY;++i) CHECK(tile_history_step(h,&map,false)==HENKA_SUCCESS);
    CHECK(henka_tilemap2d_get(&map,0,0,&value)==HENKA_SUCCESS && value==108);
    CHECK(tile_history_step(h,&map,false)==HENKA_ERROR_INVALID_STATE);
    for (size_t i=0;i<TILE_HISTORY_CAPACITY;++i) CHECK(tile_history_step(h,&map,true)==HENKA_SUCCESS);
    CHECK(henka_tilemap2d_get(&map,0,0,&value)==HENKA_SUCCESS && value==140);
    CHECK(tile_history_paint(h,&map,(henka_tilemap2d_rect){0,0,17,16},1)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(tile_history_paint(h,&map,(henka_tilemap2d_rect){1000000,0,2,1},1)==HENKA_ERROR_INVALID_ARGUMENT);
    h->last_revision=UINT64_MAX;
    CHECK(tile_history_paint(h,&map,(henka_tilemap2d_rect){0,0,1,1},3)==HENKA_ERROR_LIMIT);
    CHECK(henka_tilemap2d_get(&map,0,0,&value)==HENKA_SUCCESS && value==140);
    puts("Tile brush history: 256-cell cross-chunk paint/erase, rollback, branch, rollover, undo/redo and exhaustion passed");
    result=0;
cleanup:
    free(h);return result;
}
