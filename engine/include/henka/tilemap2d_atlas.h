#ifndef HENKA_TILEMAP2D_ATLAS_H
#define HENKA_TILEMAP2D_ATLAS_H
#include <henka/tilemap2d.h>

typedef struct henka_tilemap2d_atlas_grid {
    uint32_t texture_width, texture_height;
    uint32_t x, y, tile_width, tile_height;
    uint32_t columns, rows, spacing_x, spacing_y;
    float pixels_per_unit;
    bool texture_vertically_flipped;
} henka_tilemap2d_atlas_grid;

/* Generate sorted contiguous tile IDs 1..columns*rows, top-left row first.
 * Zero remains empty. All definitions use centered pivots, the supplied
 * texture key, default unlit material and no collision. Callers can author
 * collision attributes afterward. NULL/0 measures. On insufficient capacity
 * only required_count changes; invalid requests preserve all outputs.
 * Grid, output array and count must be disjoint. No allocation or I/O. */
henka_result henka_tilemap2d_grid_definitions(const henka_tilemap2d_atlas_grid* grid,
    uint64_t texture_key, henka_tilemap2d_definition* definitions, size_t capacity,
    size_t* required_count);
#endif
