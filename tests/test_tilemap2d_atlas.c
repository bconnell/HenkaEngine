#include <henka/tilemap2d_atlas.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"line %d: %s\n",__LINE__,#x); return 1; } } while (0)
int main(void)
{
    henka_tilemap2d_atlas_grid g={64,64,1,2,8,7,5,6,2,3,16,true};
    henka_tilemap2d_definition defs[30]={0};
    size_t n=99;
    CHECK(henka_tilemap2d_grid_definitions(&g,7,NULL,0,&n)==HENKA_SUCCESS && n==30);
    CHECK(henka_tilemap2d_grid_definitions(&g,7,defs,29,&n)==HENKA_ERROR_LIMIT && n==30 && defs[0].tile==0);
    CHECK(henka_tilemap2d_grid_definitions(&g,7,defs,30,&n)==HENKA_SUCCESS && n==30);
    for (size_t i=0;i<n;++i)
    {
        const henka_tilemap2d_definition* d=&defs[i];
        henka_sprite2d_quad q;
        CHECK(d->tile==i+1 && d->texture_key==7 && d->material_key==0 && d->collision_layer==0 && !d->trigger && !d->one_way);
        CHECK(d->region.x==1+(i%5)*10 && d->region.y==2+(i/5)*10 && d->region.texture_vertically_flipped);
        CHECK(henka_sprite2d_build_quad(&d->region,&q)==HENKA_SUCCESS);
    }
    n=99; g.spacing_x=UINT32_MAX;
    CHECK(henka_tilemap2d_grid_definitions(&g,7,defs,30,&n)==HENKA_ERROR_INVALID_ARGUMENT && n==99 && defs[0].tile==1);
    g.spacing_x=2; g.pixels_per_unit=NAN;
    CHECK(henka_tilemap2d_grid_definitions(&g,7,defs,30,&n)==HENKA_ERROR_INVALID_ARGUMENT && n==99);
    g.pixels_per_unit=16;
    CHECK(henka_tilemap2d_grid_definitions(&g,0,defs,30,&n)==HENKA_ERROR_INVALID_ARGUMENT && n==99);
    CHECK(henka_tilemap2d_grid_definitions(&g,7,defs,30,(size_t*)defs)==HENKA_ERROR_INVALID_ARGUMENT);
    g=(henka_tilemap2d_atlas_grid){256,256,0,0,1,1,256,256,0,0,1,false};
    henka_tilemap2d_definition* big=calloc(HENKA_TILEMAP2D_MAX_RECT_CELLS,sizeof(*big));
    CHECK(big!=NULL);
    CHECK(henka_tilemap2d_grid_definitions(&g,8,big,HENKA_TILEMAP2D_MAX_RECT_CELLS,&n)==HENKA_SUCCESS && n==65536);
    for (size_t i=0;i<n;++i)
        CHECK(big[i].tile==i+1 && big[i].region.x==i%256 && big[i].region.y==i/256);
    free(big);
    g.rows=257; n=99;
    CHECK(henka_tilemap2d_grid_definitions(&g,8,NULL,0,&n)==HENKA_ERROR_INVALID_ARGUMENT && n==99);
    puts("tile atlas: padded grid, 65536-cell limit, canonical quad, overlap and rejection checks passed");
    return 0;
}
