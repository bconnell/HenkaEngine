#ifndef HENKA_ANIMATION2D_ASSET_H
#define HENKA_ANIMATION2D_ASSET_H
#include <henka/scene2d_runtime.h>

#define HENKA_ANIMATION2D_ASSET_VERSION 1U
#define HENKA_ANIMATION2D_ASSET_MAX_BYTES (24U + 16U*HENKA_ANIMATION2D_MAX_STATES + 12U*HENKA_ANIMATION2D_MAX_TOTAL_FRAMES + 40U*HENKA_ANIMATION2D_MAX_TRANSITIONS)
typedef struct henka_animation2d_asset_counts { size_t states, frames, transitions; } henka_animation2d_asset_counts;
/* Arrays and output graph must remain alive and disjoint. Allocate only
 * the inspected counts; no hidden allocations or native pointer encoding. */
typedef struct henka_animation2d_asset_storage {
    henka_animation2d_state_def* states;
    henka_sprite2d_frame* frames;
    henka_animation2d_transition* transitions;
    henka_animation2d_asset_counts capacity;
} henka_animation2d_asset_storage;
/* HAG2 v1, little endian, exact length, CRC32 (not authentication).
 * Inspect verifies all wire semantics before returning counts. Decode
 * validates before writing any array or publishing the borrowed graph. */
henka_result henka_animation2d_asset_inspect(const void* bytes,size_t size,henka_animation2d_asset_counts* out);
henka_result henka_animation2d_asset_decode(const void* bytes,size_t size,
    const henka_animation2d_asset_storage* storage,henka_animation2d_graph* out);
/* NULL/0 measures size. LIMIT publishes required size only. Graph, input
 * arrays, output bytes and required-size storage must not overlap. */
henka_result henka_animation2d_asset_encode(const henka_animation2d_graph* graph,
    void* bytes,size_t capacity,size_t* required);
/* File reads use caller scratch and validate before publishing size/counts.
 * Scratch may change on failure; it must not contain active graph storage.
 * Save uses a trusted root, confined relative paths and exclusive sibling
 * temporary creation before atomic replacement. No symlink sandbox or
 * power-loss durability guarantee. Existing foreign temporaries are kept. */
henka_result henka_animation2d_asset_read_file(const char* root,const char* relative,
    void* bytes,size_t capacity,size_t* out_size,henka_animation2d_asset_counts* out_counts);
henka_result henka_animation2d_asset_save_file(const henka_animation2d_graph* graph,
    const char* root,const char* relative,void* bytes,size_t capacity);
#endif
