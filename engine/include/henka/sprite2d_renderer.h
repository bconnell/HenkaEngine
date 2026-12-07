#ifndef HENKA_SPRITE2D_RENDERER_H
#define HENKA_SPRITE2D_RENDERER_H

#include <henka/scene2d_runtime.h>
#include <henka/texture.h>

/* Sorted unique keys with live caller-owned RGBA8 textures from this engine. */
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
 * Submit from update, keep data alive, or cancel with NULL. Only unlit
 * material_key=0 is supported. Pending submissions cannot be overwritten. */
henka_result henka_engine_submit_sprites2d(
    henka_engine* engine, const henka_sprite2d_submission* submission);

#endif
