#ifndef HENKA_TILEMAP2D_NAVIGATION_H
#define HENKA_TILEMAP2D_NAVIGATION_H

#include <henka/tilemap2d.h>

typedef struct henka_tilemap2d_point { int32_t x, y; } henka_tilemap2d_point;
typedef struct henka_tilemap2d_navigation_node {
    uint32_t predecessor, queued;
} henka_tilemap2d_navigation_node;
typedef struct henka_tilemap2d_navigation_policy {
    uint32_t blocking_layers;
    bool block_occupied; /* Explicit occupancy-only layout inspection. */
    bool block_empty;
} henka_tilemap2d_navigation_policy;

/* Deterministic shortest cardinal route in a bounded rectangle, including
 * both endpoints. Equal-length routes prefer +Y,+X,-Y,-X in BFS order.
 * Collision masks use canonical tile definitions: triggers do not block,
 * matching one-way tiles conservatively block in both directions.
 * This is point-agent navigation, not swept-body clearance or live physics.
 * A blocked endpoint or unreachable goal succeeds with zero points.
 * Unknown tiles inside the rectangle reject the query, even off the route.
 * Scratch must hold at least width*height nodes. NULL/0 path counts only;
 * insufficient path capacity writes only required_count. All storage must
 * be disjoint; scratch may change on failure, path and count otherwise do not.
 * No allocation, map mutation, caching, hidden clock or unbounded search. */
henka_result henka_tilemap2d_find_path(const henka_tilemap2d* map,
    henka_tilemap2d_rect bounds, const henka_tilemap2d_definition* definitions,
    size_t definition_count, henka_tilemap2d_navigation_policy policy,
    henka_tilemap2d_point start, henka_tilemap2d_point goal,
    henka_tilemap2d_navigation_node* scratch, size_t scratch_capacity,
    henka_tilemap2d_point* path, size_t capacity, size_t* required_count);

#endif
