#ifndef HENKA_SCENE_DOCUMENT2D_H
#define HENKA_SCENE_DOCUMENT2D_H

#include <henka/scene_document.h>
#include <henka/sprite2d_renderer.h>

typedef struct henka_scene_document2d henka_scene_document2d;

/* Build an independent presentation scene from a validated planar document.
 * Requires an authored canonical 2D camera, confined file-backed atlases and
 * sprite/group objects. Rejects 3D sources/materials, enabled audio,
 * interaction, physics/controllers and behavior attachments rather than
 * silently discarding gameplay. Does not project 3D environment settings.
 * The document remains authoritative and unmodified; the existing asset
 * manager owns textures and may retain normal cache entries on failure.
 * *out must initially be NULL; failures leave it unchanged. The projection
 * owns its scene, identity map and sorted deduplicated texture bindings.
 * The manager must outlive it. */
henka_result henka_scene_document2d_create(const henka_scene_document* document,
    henka_asset_manager* assets, henka_camera2d_viewport viewport,
    henka_scene_document2d** out);
/* Release only after any queued sprite frame has completed or been canceled. */
void henka_scene_document2d_destroy(henka_scene_document2d* projection);
const henka_scene* henka_scene_document2d_scene(const henka_scene_document2d* projection);
henka_result henka_scene_document2d_entity(const henka_scene_document2d* projection,
    henka_scene_document_id id, henka_entity* out);
henka_result henka_scene_document2d_object(const henka_scene_document2d* projection,
    henka_entity entity, henka_scene_document_id* out);
const henka_sprite2d_texture_binding* henka_scene_document2d_textures(
    const henka_scene_document2d* projection, size_t* count);
/* Set only the projection's inspection camera; the authored document is unchanged.
 * The camera must satisfy the planar view contract; aspect is resized to viewport. */
henka_result henka_scene_document2d_set_view_camera(henka_scene_document2d* projection,
    const henka_camera* camera, henka_camera2d_viewport viewport);
henka_result henka_scene_document2d_resize(henka_scene_document2d* projection,
    henka_camera2d_viewport viewport);
/* Existing one-shot frame submission contract; arrays and projection must
 * remain live until completion or cancellation. Uses the owning manager's engine. */
henka_result henka_scene_document2d_submit(henka_engine* engine,
    const henka_scene_document2d* projection, henka_sprite2d_item* items,
    henka_sprite2d_draw* draws, henka_sprite2d_batch* batches, size_t capacity, size_t* required);

#endif
