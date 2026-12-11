#ifndef HENKA_TILESET2D_ASSET_H
#define HENKA_TILESET2D_ASSET_H
#include <henka/tilemap2d_atlas.h>

#define HENKA_TILESET2D_ASSET_VERSION 1U
#define HENKA_TILESET2D_MAX_COLLISIONS 4096U
#define HENKA_TILESET2D_ASSET_MAX_BYTES (44U+12U*HENKA_TILESET2D_MAX_COLLISIONS+20U*HENKA_TILEMAP2D_MAX_RULES)

/* H2TS describes a uniform atlas grid, sparse nonzero collision overrides
 * and authored terrain rules. The owning layer supplies the atlas path.
 * Runtime texture keys, material keys and map cells are never persisted. */
typedef struct henka_tileset2d_header {
    uint32_t texture_width,texture_height,tile_width,tile_height;
    uint64_t seed;
    size_t collision_count,rule_count;
} henka_tileset2d_header;
typedef struct henka_tileset2d_collision {
    henka_tile2d_id tile;
    uint32_t layer;
    bool trigger,one_way;
} henka_tileset2d_collision;
typedef struct henka_tileset2d_asset {
    henka_tileset2d_header header;
    const henka_tileset2d_collision* collisions;
    const henka_tilemap2d_rule* rules;
} henka_tileset2d_asset;
typedef struct henka_tileset2d_storage {
    henka_tileset2d_collision* collisions;
    henka_tilemap2d_rule* rules;
    size_t collision_capacity,rule_capacity;
} henka_tileset2d_storage;

/* Exact length, little endian, CRC32 (corruption detection, not authentication).
 * Inspect validates all semantics. Decode validates before writing any array
 * or publishing the borrowed asset view. Encode NULL/0 measures; on LIMIT
 * only required changes. All input/output storage must remain disjoint. */
henka_result henka_tileset2d_asset_inspect(const void* bytes,size_t size,henka_tileset2d_header* out);
henka_result henka_tileset2d_asset_decode(const void* bytes,size_t size,
    const henka_tileset2d_storage* storage,henka_tileset2d_asset* out);
henka_result henka_tileset2d_asset_encode(const henka_tileset2d_asset* asset,
    void* bytes,size_t capacity,size_t* required);
/* Materialize the existing canonical tile definitions. Reject incompatible
 * atlas geometry before writing; only the supplied key is runtime identity.
 * Rule arrays remain in the asset and are passed to terrain projection.
 * NULL/0 measures, LIMIT publishes required count only. */
henka_result henka_tileset2d_asset_definitions(const henka_tileset2d_asset* asset,
    const henka_tilemap2d_atlas_grid* grid,uint64_t texture_key,
    henka_tilemap2d_definition* definitions,size_t capacity,size_t* required);

/* Bounded reads under a trusted project root. Scratch may change on failure;
 * out_size and out_header publish only after complete wire validation.
 * Save/create use exclusive sibling temporaries and existing atomic file
 * publication primitives; create never replaces an existing destination.
 * No symlink sandbox or power-loss durability guarantee. */
henka_result henka_tileset2d_asset_read_file(const char* root,const char* relative,
    void* bytes,size_t capacity,size_t* out_size,henka_tileset2d_header* out_header);
henka_result henka_tileset2d_asset_save_file(const henka_tileset2d_asset* asset,
    const char* root,const char* relative,void* bytes,size_t capacity);
henka_result henka_tileset2d_asset_create_file(const henka_tileset2d_asset* asset,
    const char* root,const char* relative,void* bytes,size_t capacity);

/* Convenience ownership for real file-backed consumers. Opens one validated
 * snapshot and allocates only the inspected record arrays. *out must be NULL.
 * Borrowed view remains valid until destruction; no implicit file watching. */
typedef struct henka_tileset2d_loaded henka_tileset2d_loaded;
henka_result henka_tileset2d_open(const char* root,const char* relative,henka_tileset2d_loaded** out);
const henka_tileset2d_asset* henka_tileset2d_view(const henka_tileset2d_loaded* loaded);
void henka_tileset2d_close(henka_tileset2d_loaded* loaded);

#endif
