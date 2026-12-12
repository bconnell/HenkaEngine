#ifndef HENKA_TILE_NAVIGATION_PREVIEW_H
#define HENKA_TILE_NAVIGATION_PREVIEW_H
#include <henka/tilemap2d_navigation.h>

#define TILE_NAV_PREVIEW_MARGIN 8
#define TILE_NAV_PREVIEW_MAX_CELLS 4096U

/* Include both endpoints plus a bounded detour margin. If the padded
 * rectangle exceeds the preview budget, reject rather than silently crop. */
static inline bool tile_nav_preview_bounds(henka_tilemap2d_point start,
    henka_tilemap2d_point goal,henka_tilemap2d_rect* out)
{
    const int64_t limit=HENKA_TILEMAP2D_COORD_LIMIT;
    if (!out || start.x < -limit || start.x > limit || start.y < -limit || start.y > limit ||
        goal.x < -limit || goal.x > limit || goal.y < -limit || goal.y > limit) return false;
    int64_t x0=(start.x<goal.x?start.x:goal.x)-TILE_NAV_PREVIEW_MARGIN;
    int64_t y0=(start.y<goal.y?start.y:goal.y)-TILE_NAV_PREVIEW_MARGIN;
    int64_t x1=(start.x>goal.x?start.x:goal.x)+TILE_NAV_PREVIEW_MARGIN;
    int64_t y1=(start.y>goal.y?start.y:goal.y)+TILE_NAV_PREVIEW_MARGIN;
    if (x0 < -limit) x0=-limit;
    if (y0 < -limit) y0=-limit;
    if (x1 > limit) x1=limit;
    if (y1 > limit) y1=limit;
    const int64_t width=x1-x0+1,height=y1-y0+1;
    if (width>TILE_NAV_PREVIEW_MAX_CELLS/height) return false;
    *out=(henka_tilemap2d_rect){(int32_t)x0,(int32_t)y0,(uint32_t)width,(uint32_t)height};
    return true;
}
#endif
