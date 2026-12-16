#ifndef HENKA_TILEMAP2D_H
#define HENKA_TILEMAP2D_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <henka/math.h>
#include <henka/result.h>
#include <henka/scene2d_runtime.h>
#include <henka/physics2d.h>

#define HENKA_TILEMAP2D_CHUNK_SIDE 16
#define HENKA_TILEMAP2D_CHUNK_CELLS 256U
#define HENKA_TILEMAP2D_MAX_CHUNKS 4096U
#define HENKA_TILEMAP2D_COORD_LIMIT 1000000
#define HENKA_TILEMAP2D_MAX_RECT_CELLS 65536U

/* Zero is empty; nonzero values refer to caller-resolved stable tile IDs. */
typedef uint64_t henka_tile2d_id;
typedef struct henka_tilemap2d_cell { int32_t x, y; henka_tile2d_id tile; } henka_tilemap2d_cell;
typedef struct henka_tilemap2d_rect { int32_t x, y; uint32_t width, height; } henka_tilemap2d_rect;
/* Storage is caller-owned and must not be mutated or aliased during use.
 * Chunk and map fields are private implementation state, exposed for bounded
 * static allocation. A single map represents one tile layer. */
typedef struct henka_tilemap2d_chunk {
    int32_t x, y;
    uint32_t occupied;
    henka_tile2d_id tiles[HENKA_TILEMAP2D_CHUNK_CELLS];
} henka_tilemap2d_chunk;
typedef struct henka_tilemap2d {
    henka_tilemap2d_chunk* chunks;
    size_t count, capacity;
} henka_tilemap2d;

henka_result henka_tilemap2d_init(henka_tilemap2d* map, henka_tilemap2d_chunk* storage, size_t capacity);
size_t henka_tilemap2d_chunk_count(const henka_tilemap2d* map);
henka_result henka_tilemap2d_get(const henka_tilemap2d* map, int32_t x, int32_t y, henka_tile2d_id* out_tile);
henka_result henka_tilemap2d_set(henka_tilemap2d* map, int32_t x, int32_t y, henka_tile2d_id tile);
/* Paint/erase a bounded rectangle atomically; capacity failure changes nothing. */
henka_result henka_tilemap2d_fill(henka_tilemap2d* map, henka_tilemap2d_rect rect, henka_tile2d_id tile);
/* N,E,S,W,NE,SE,SW,NW in bits 0..7. Diagonal bits require both adjacent
 * cardinals. Neighbors match the nonzero center tile ID, across chunks. */
henka_result henka_tilemap2d_neighbor_mask(const henka_tilemap2d* map, int32_t x, int32_t y, uint8_t* out_mask);
/* Query occupied cells in deterministic row-major order, +Y then +X.
 * Pass NULL/0 for count-only. On insufficient capacity, no output cells
 * are written and the required count is returned with HENKA_ERROR_LIMIT. */
henka_result henka_tilemap2d_query(const henka_tilemap2d* map, henka_tilemap2d_rect rect,
    henka_tilemap2d_cell* cells, size_t capacity, size_t* out_count);
/* Floor-based mapping: each cell covers [origin+n*size, origin+(n+1)*size). */
henka_result henka_tilemap2d_world_to_cell(henka_vec2 world, henka_vec2 origin, henka_vec2 cell_size,
    int32_t* out_x, int32_t* out_y);


/* Canonical versioned little-endian layer payload; no allocation or file I/O.
 * Buffers, map storage and output size must be disjoint. NULL/0 measures.
 * Insufficient capacity reports required size without writing bytes. */
henka_result henka_tilemap2d_encode(const henka_tilemap2d* map, uint8_t* bytes,
    size_t capacity, size_t* out_size);
/* Replace an initialized layer only after validating the complete payload,
 * canonical ordering, exact size and destination chunk capacity. */
henka_result henka_tilemap2d_decode(henka_tilemap2d* map, const uint8_t* bytes, size_t size);
/* Validate the complete wire payload and measure its occupied cells and
 * required sparse chunks. Outputs must be distinct, disjoint from bytes,
 * and remain unchanged on failure. */
henka_result henka_tilemap2d_inspect(const uint8_t* bytes,size_t size,
    size_t* out_cells,size_t* out_chunks);



/* Confined H2TM file operations use the existing layer codec. Scratch must
 * be disjoint from the map and its complete chunk allocation. Loading is
 * transactional and reads at most the destination's maximum encoded size
 * or supplied byte capacity, whichever is smaller. Save uses an exclusive
 * sibling temporary file; an existing temporary is never removed or opened
 * for writing. The caller retains map storage and scratch ownership. */
henka_result henka_tilemap2d_save_file(const henka_tilemap2d* map,
    const char* root, const char* relative, uint8_t* bytes, size_t capacity);
/* Create-only variant: publish complete encoded bytes without replacing
 * an existing destination. Fails closed on unsupported filesystems. */
henka_result henka_tilemap2d_create_file(const henka_tilemap2d* map,
    const char* root, const char* relative, uint8_t* bytes, size_t capacity);
henka_result henka_tilemap2d_load_file(henka_tilemap2d* map,
    const char* root, const char* relative, uint8_t* bytes, size_t capacity);
/* Load a confined immutable layer with storage measured from validated file
 * contents. The caller owns the handle; its borrowed map is valid until close.
 * A failed open leaves the initially NULL output unchanged. */
typedef struct henka_tilemap2d_loaded henka_tilemap2d_loaded;
henka_result henka_tilemap2d_open(const char* root,const char* relative,
    henka_tilemap2d_loaded** out);
const henka_tilemap2d* henka_tilemap2d_view(const henka_tilemap2d_loaded* loaded);
void henka_tilemap2d_close(henka_tilemap2d_loaded* loaded);


/* Resolved tile definitions are immutable and sorted by unique tile ID.
 * Collision layer zero means noncolliding; trigger and one-way are mutually
 * exclusive. A centered atlas pivot is required for cell-filling sprites. */
typedef struct henka_tilemap2d_definition {
    henka_tile2d_id tile;
    henka_sprite2d_region region;
    uint64_t texture_key, material_key;
    uint32_t collision_layer;
    bool trigger, one_way;
} henka_tilemap2d_definition;
/* Validate all occupied tile identities against sorted definitions, not just
 * a visible rectangle. No rendering, allocation or map mutation. Unknown
 * tile IDs are asset-source errors. */
henka_result henka_tilemap2d_validate_definitions(const henka_tilemap2d* map,
    const henka_tilemap2d_definition* definitions,size_t definition_count);
typedef struct henka_tilemap2d_layout {
    henka_vec2 origin, cell_size;
    uint64_t id_base;
} henka_tilemap2d_layout;
/* IDs are stable by cell coordinate and caller-provided namespace base.
 * Reserve a disjoint span of (2*COORD_LIMIT+1)^2 IDs per layer.
 * Arrays and count must not alias map or definitions. NULL/0 counts only;
 * invalid input or insufficient capacity never writes partial arrays. */
henka_result henka_tilemap2d_build_sprites(const henka_tilemap2d* map, henka_tilemap2d_rect rect,
    const henka_tilemap2d_definition* definitions, size_t definition_count,
    henka_tilemap2d_layout layout, float depth, int32_t layer, int32_t order,
    henka_sprite2d_item* items, size_t capacity, size_t* out_count);
/* Project all occupied cells in canonical chunk/slot order, without scanning
 * empty space between chunks. Uses the same cell identity and sprite geometry
 * as region projection. NULL/0 counts; absolute draw-limit and insufficient
 * capacity report the required count without writing items. On other errors
 * outputs are unchanged. All caller storage must be disjoint and stable. */
henka_result henka_tilemap2d_build_all_sprites(const henka_tilemap2d* map,
    const henka_tilemap2d_definition* definitions, size_t definition_count,
    henka_tilemap2d_layout layout, float depth, int32_t layer, int32_t order,
    henka_sprite2d_item* items, size_t capacity, size_t* out_count);
henka_result henka_tilemap2d_build_collision(const henka_tilemap2d* map, henka_tilemap2d_rect rect,
    const henka_tilemap2d_definition* definitions, size_t definition_count,
    henka_tilemap2d_layout layout, henka_physics2d_box* boxes, size_t capacity, size_t* out_count);


/* Whole-layer collision projection visits occupied chunks only. Uses the
 * original terrain ID even when a different visual variant is selected.
 * Canonical chunk/slot order; same identity and geometry as region projection.
 * NULL/0 measures, LIMIT reports required count, other errors preserve outputs.
 * Caller storage must be disjoint and stable. */
henka_result henka_tilemap2d_build_all_collision(const henka_tilemap2d* map,
    const henka_tilemap2d_definition* definitions,size_t definition_count,
    henka_tilemap2d_layout layout,henka_physics2d_box* boxes,size_t capacity,size_t* out_count);

/* Reversible compare-and-swap brush command. Entries must be unique and
 * sorted by chunk Y, chunk X, local slot. before/after may be zero but must
 * differ. All expected values and final capacity are checked before edits.
 * Reverse applies the same command with expected and replacement swapped. */
typedef struct henka_tilemap2d_edit {
    int32_t x, y;
    henka_tile2d_id before, after;
} henka_tilemap2d_edit;
henka_result henka_tilemap2d_apply_edits(henka_tilemap2d* map,
    const henka_tilemap2d_edit* edits, size_t count, bool reverse);

#define HENKA_TILEMAP2D_MAX_RULES 4096U
/* Match the existing same-terrain adjacency mask without mutating terrain.
 * Highest priority wins; equally ranked matches use positive relative
 * weights and a reproducible coordinate/seed hash in authored rule order.
 * No match returns the canonical terrain ID; empty cells return zero. */
typedef struct henka_tilemap2d_rule {
    henka_tile2d_id terrain, variant;
    uint8_t required, forbidden;
    int32_t priority;
    uint32_t weight;
} henka_tilemap2d_rule;
henka_result henka_tilemap2d_resolve_variant(const henka_tilemap2d* map, int32_t x, int32_t y,
    const henka_tilemap2d_rule* rules, size_t count, uint64_t seed, henka_tile2d_id* out_variant);


/* Rules must be grouped by ascending terrain ID; authored order within
 * each group is preserved. Visual variants never change collision IDs. */
#define HENKA_TILEMAP2D_MAX_TERRAIN_RULES 256U
henka_result henka_tilemap2d_build_terrain_sprites(const henka_tilemap2d* map, henka_tilemap2d_rect rect,
    const henka_tilemap2d_definition* definitions, size_t definition_count,
    const henka_tilemap2d_rule* rules, size_t rule_count, uint64_t seed,
    henka_tilemap2d_layout layout, float depth, int32_t layer, int32_t order,
    henka_sprite2d_item* items, size_t capacity, size_t* out_count);

/* Sparse whole-layer terrain projection. All rule identities and occupied
 * canonical terrain IDs must resolve, including rules not currently matched.
 * Visual variants affect artwork only, never collision or cell identity.
 * Same bounds, ordering and output contract as build_all_sprites. */
henka_result henka_tilemap2d_build_all_terrain_sprites(const henka_tilemap2d* map,
    const henka_tilemap2d_definition* definitions,size_t definition_count,
    const henka_tilemap2d_rule* rules,size_t rule_count,uint64_t seed,
    henka_tilemap2d_layout layout,float depth,int32_t layer,int32_t order,
    henka_sprite2d_item* items,size_t capacity,size_t* out_count);

#endif
