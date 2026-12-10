#ifndef HENKA_SPRITE2D_RENDERER_H
#define HENKA_SPRITE2D_RENDERER_H

#include <henka/scene2d_runtime.h>
#include <henka/texture.h>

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
} henka_sprite2d_submission;

/* One-shot main viewport presentation before UI, replacing 3D for that frame.
 * Descriptor copied; arrays and textures borrowed until frame completion.
 * Submit from update, keep data and atlas payloads unchanged until completion,
 * or cancel with NULL. Managed atlases are pinned in the frame residency scope
 * and drawn before residency requests may replace their payload. Only unlit
 * material_key=0 and the current RGBA8 backend are supported. Pending
 * submissions cannot be overwritten. */
henka_result henka_engine_submit_sprites2d(
    henka_engine* engine, const henka_sprite2d_submission* submission);


/* Collect the scene's canonical sprite components using its current camera
 * and engine viewport, prepare sorted draws and queue a one-shot frame.
 * All work arrays must have capacity for every scene sprite, including
 * invisible ones. On LIMIT, required_count reports the needed capacity.
 * Scratch arrays may change on other failures; the engine queue does not.
 * Draws, batches and texture bindings are borrowed through frame end or
 * cancellation. An already pending frame is rejected before scratch writes.
 * Only the current unlit RGBA8 texture path is supported; both caller-owned
 * and registered managed texture identities are accepted. */
henka_result henka_engine_submit_scene_sprites2d(henka_engine* engine,
    const henka_scene* scene, henka_sprite2d_item* items,
    henka_sprite2d_draw* draws, henka_sprite2d_batch* batches, size_t capacity,
    const henka_sprite2d_texture_binding* textures, size_t texture_count,
    size_t* required_count);

#endif
