#ifndef HENKA_SPRITE2D_RENDERER_H
#define HENKA_SPRITE2D_RENDERER_H

#include <henka/scene2d_runtime.h>
#include <henka/texture.h>
#include <henka/assets.h>

/* Sorted unique keys with live caller-owned or registered asset-manager-owned
 * RGBA8 textures from this engine. Fallback aliases are never atlases. */
typedef struct henka_sprite2d_texture_binding {
    uint64_t key;
    henka_texture* texture;
} henka_sprite2d_texture_binding;

typedef struct henka_sprite2d_submission {
    henka_camera camera;
    const henka_sprite2d_draw* draws;
    size_t draw_count;
    const henka_sprite2d_batch* batches;
    size_t batch_count;
    const henka_sprite2d_texture_binding* textures;
    size_t texture_count;
    const henka_light2d_frame* lighting; /* Optional immutable borrowed frame. */
} henka_sprite2d_submission;

/* One-shot main viewport presentation before UI, replacing 3D for that frame.
 * Descriptor copied; arrays and textures borrowed until frame completion.
 * Submit from update, keep data and atlas payloads unchanged until completion,
 * or cancel with NULL. The optional lighting frame has the same lifetime.
 * Managed atlases are pinned in the frame residency scope
 * and drawn before residency requests may replace their payload. Only
 * built-in alpha/additive blend materials and the current RGBA8 backend are supported; optional
 * frame lighting is evaluated in linear RGB per fragment. Pending
 * submissions cannot be overwritten. */
henka_result henka_engine_submit_sprites2d(
    henka_engine* engine, const henka_sprite2d_submission* submission);


/* Preflight for clients that prepare their own scratch before submission.
 * Returns false for NULL. The engine remains the sole queue owner. */
bool henka_engine_sprites2d_pending(const henka_engine* engine);

/* Prepare and submit a caller-composed immutable sprite snapshot using the
 * same checked atlas and viewport path as canonical scene submission. Queue
 * ownership and borrowed scratch/binding lifetime are identical. Count
 * above capacity returns LIMIT, pending submissions are rejected before
 * writes, and failed validation never publishes a new frame. */
henka_result henka_engine_submit_sprite_items2d(henka_engine* engine,
    const henka_camera* camera,const henka_sprite2d_item* items,size_t count,
    henka_sprite2d_draw* draws,henka_sprite2d_batch* batches,size_t capacity,
    const henka_sprite2d_texture_binding* textures,size_t texture_count);

/* Same checked snapshot submission with optional per-fragment lighting.
 * Lighting is borrowed through frame end, just like the texture table. */
henka_result henka_engine_submit_sprite_items2d_lit(henka_engine* engine,
    const henka_camera* camera,const henka_sprite2d_item* items,size_t count,
    henka_sprite2d_draw* draws,henka_sprite2d_batch* batches,size_t capacity,
    const henka_sprite2d_texture_binding* textures,size_t texture_count,const henka_light2d_frame* lighting);

/* Collect the scene's canonical sprite components using its current camera
 * and engine viewport, prepare sorted draws and queue a one-shot frame.
 * All work arrays must have capacity for every scene sprite, including
 * invisible ones. On LIMIT, required_count reports the needed capacity.
 * Scratch arrays may change on other failures; the engine queue does not.
 * Draws, batches and texture bindings are borrowed through frame end or
 * cancellation. An already pending frame is rejected before scratch writes.
 * The current RGBA8 texture path supports built-in alpha/additive blending; both caller-owned
 * and registered managed texture identities are accepted. */
henka_result henka_engine_submit_scene_sprites2d(henka_engine* engine,
    const henka_scene* scene, henka_sprite2d_item* items,
    henka_sprite2d_draw* draws, henka_sprite2d_batch* batches, size_t capacity,
    const henka_sprite2d_texture_binding* textures, size_t texture_count,
    size_t* required_count);

/* Compose the canonical scene sprite snapshot with immutable extra items
 * (for example document tile cells). Extra items and all output/scratch
 * storage must be disjoint. Reject an already pending frame before writing
 * any scratch or required count, matching canonical scene submission. */
henka_result henka_engine_submit_scene_and_items2d(henka_engine* engine,
    const henka_scene* scene,const henka_sprite2d_item* extra_items,size_t extra_count,
    henka_sprite2d_item* items,henka_sprite2d_draw* draws,henka_sprite2d_batch* batches,size_t capacity,
    const henka_sprite2d_texture_binding* textures,size_t texture_count,size_t* required_count);

/* Resolve a confined file-backed RGBA8 atlas for sprites or tile layers,
 * without requiring a scene entity. The existing cache owns the returned
 * texture. Validates actual dimensions/orientation and canonical descriptor;
 * rejects fallback and runtime-only identities. Output is unchanged on
 * failure; normal cache entries may remain. Caller owns the key namespace. */
henka_result henka_assets_resolve_sprite2d_atlas(henka_asset_manager* manager,
    const char* path,const henka_texture_descriptor* descriptor,
    const henka_sprite2d_region* region,uint64_t texture_key,
    henka_sprite2d_texture_binding* out_binding);

/* Apply a file-backed atlas to an existing canonical scene entity. The
 * manager resolves the confined asset path and descriptor using its normal
 * cache. Runtime-only identities, fallback textures, incompatible formats,
 * atlas dimensions and orientation are rejected. The scene component and
 * output binding are published only on success. The manager may retain a
 * normal cache entry after a failed edit. The caller owns the texture-key
 * namespace, retains the authored path/descriptor, and includes the returned
 * borrowed binding in its sorted submission table. No ownership transfer. */
henka_result henka_assets_apply_sprite2d_atlas(henka_asset_manager* manager,
    henka_scene* scene,henka_entity entity,const char* path,const henka_texture_descriptor* descriptor,
    const henka_scene_sprite2d* sprite,henka_sprite2d_texture_binding* out_binding);

#endif
