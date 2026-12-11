#include "navigation_preview.h"
#include <stdio.h>
#define CHECK(x) do {if (!(x)) {fprintf(stderr,"line %d: %s\n",__LINE__,#x);return 1;}} while (0)
int main(void)
{
    henka_tilemap2d_rect r={0};
    const henka_tilemap2d_point a={-17,-17},b={-10,-10};
    CHECK(tile_nav_preview_bounds(a,b,&r) && r.x==-25 && r.y==-25 && r.width==24 && r.height==24);
    CHECK(tile_nav_preview_bounds(b,a,&r) && r.x==-25 && r.y==-25 && r.width==24 && r.height==24);
    CHECK(tile_nav_preview_bounds((henka_tilemap2d_point){-1000000,-1000000},(henka_tilemap2d_point){-1000000,-1000000},&r));
    CHECK(r.x==-1000000 && r.y==-1000000 && r.width==9 && r.height==9);
    CHECK(tile_nav_preview_bounds((henka_tilemap2d_point){1000000,1000000},(henka_tilemap2d_point){1000000,1000000},&r));
    CHECK(r.x==999992 && r.y==999992 && r.width==9 && r.height==9);
    for (int32_t x=0;x<100;++x)
        for (int32_t y=0;y<100;++y)
        {
            r=(henka_tilemap2d_rect){77,88,99,100};
            const bool fits=(uint64_t)(x+17)*(uint64_t)(y+17)<=TILE_NAV_PREVIEW_MAX_CELLS;
            CHECK(tile_nav_preview_bounds((henka_tilemap2d_point){0,0},(henka_tilemap2d_point){x,y},&r)==fits);
            if (fits) CHECK(r.x==-8 && r.y==-8 && r.width==(uint32_t)(x+17) && r.height==(uint32_t)(y+17));
            else CHECK(r.x==77 && r.y==88 && r.width==99 && r.height==100);
        }
    CHECK(!tile_nav_preview_bounds((henka_tilemap2d_point){INT32_MIN,0},a,&r));
    CHECK(!tile_nav_preview_bounds((henka_tilemap2d_point){INT32_MAX,0},a,&r));
    puts("Tile route preview: 10000 padded bounds, coordinate edges and rejection passed");return 0;
}
