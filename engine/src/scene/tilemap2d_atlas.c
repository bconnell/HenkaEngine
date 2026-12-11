#include <henka/tilemap2d_atlas.h>

static bool overlap(const void* a, size_t n, const void* b, size_t m)
{
    const uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;
    return n && m && (x<=y ? y-x<n : x-y<m);
}
static henka_sprite2d_region region(const henka_tilemap2d_atlas_grid* g, uint32_t column, uint32_t row)
{
    return (henka_sprite2d_region){g->texture_width,g->texture_height,
        (uint32_t)((uint64_t)g->x+(uint64_t)column*((uint64_t)g->tile_width+g->spacing_x)),
        (uint32_t)((uint64_t)g->y+(uint64_t)row*((uint64_t)g->tile_height+g->spacing_y)),
        g->tile_width,g->tile_height,g->pixels_per_unit,{0.5f,0.5f},false,false,g->texture_vertically_flipped};
}
henka_result henka_tilemap2d_grid_definitions(const henka_tilemap2d_atlas_grid* g,
    uint64_t texture_key, henka_tilemap2d_definition* defs, size_t capacity, size_t* required)
{
    if (!g || !required || !texture_key || (!defs && capacity) ||
        capacity>HENKA_TILEMAP2D_MAX_RECT_CELLS ||
        overlap(g,sizeof(*g),required,sizeof(*required)) ||
        overlap(g,sizeof(*g),defs,capacity*sizeof(*defs)) ||
        overlap(defs,capacity*sizeof(*defs),required,sizeof(*required)) ||
        !g->columns || !g->rows || !g->tile_width || !g->tile_height ||
        g->columns>HENKA_TILEMAP2D_MAX_RECT_CELLS/g->rows ||
        g->x>=g->texture_width || g->y>=g->texture_height) return HENKA_ERROR_INVALID_ARGUMENT;
    /* The bounded row/column product limits both 64-bit products below. */
    const uint64_t width=(uint64_t)g->columns*g->tile_width+(uint64_t)(g->columns-1U)*g->spacing_x;
    const uint64_t height=(uint64_t)g->rows*g->tile_height+(uint64_t)(g->rows-1U)*g->spacing_y;
    if (width>g->texture_width-g->x || height>g->texture_height-g->y) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_sprite2d_quad quad;
    const henka_sprite2d_region first=region(g,0,0),last=region(g,g->columns-1U,g->rows-1U);
    if (henka_sprite2d_build_quad(&first,&quad)!=HENKA_SUCCESS ||
        henka_sprite2d_build_quad(&last,&quad)!=HENKA_SUCCESS) return HENKA_ERROR_INVALID_ARGUMENT;
    const size_t count=(size_t)g->columns*g->rows;
    *required=count;
    if (!defs) return HENKA_SUCCESS;
    if (capacity<count) return HENKA_ERROR_LIMIT;
    for (size_t i=0U;i<count;++i)
        defs[i]=(henka_tilemap2d_definition){(uint64_t)i+1U,region(g,(uint32_t)(i%g->columns),(uint32_t)(i/g->columns)),texture_key,0U,0U,false,false};
    return HENKA_SUCCESS;
}
