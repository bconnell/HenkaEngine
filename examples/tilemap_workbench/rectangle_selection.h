#ifndef HENKA_TILE_RECTANGLE_SELECTION_H
#define HENKA_TILE_RECTANGLE_SELECTION_H
#include <stdbool.h>
#include <stdint.h>

typedef struct tile_selection_rect {
    int32_t x,y;
    uint32_t width,height;
} tile_selection_rect;

/* Inclusive endpoints; normalize either drag direction and refuse oversized
 * commands before publication. The caller supplies its renderable bounds
 * and the existing history command's cell budget. */
static inline bool tile_selection_rectangle(int32_t ax,int32_t ay,int32_t bx,int32_t by,
    int32_t minimum,int32_t maximum,uint32_t max_cells,tile_selection_rect* out)
{
    if (!out || minimum>maximum || !max_cells || ax<minimum || ax>maximum ||
        ay<minimum || ay>maximum || bx<minimum || bx>maximum || by<minimum || by>maximum)
        return false;
    const int32_t x=ax<bx?ax:bx,y=ay<by?ay:by;
    const int64_t w=(int64_t)(ax>bx?ax:bx)-x+1,h=(int64_t)(ay>by?ay:by)-y+1;
    if (w>max_cells || h>max_cells || w>(int64_t)max_cells/h) return false;
    *out=(tile_selection_rect){x,y,(uint32_t)w,(uint32_t)h};
    return true;
}
#endif
