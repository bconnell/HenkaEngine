#ifndef HENKA_SCENE_DOCUMENT2D_H
#define HENKA_SCENE_DOCUMENT2D_H

#include <henka/scene_document.h>
#include <henka/sprite2d_renderer.h>
#include <henka/physics2d.h>

typedef struct henka_scene_document2d henka_scene_document2d;
#define HENKA_SCENE_DOCUMENT2D_MAX_TILE_LAYERS 32U
#define HENKA_SCENE_DOCUMENT2D_MAX_TILE_DRAWS 16384U

/* Build an independent presentation scene from a validated planar document.
 * Requires an authored canonical 2D camera, confined file-backed atlases and
 * sprite/group objects. Tile-layer documents require create_with_root.
 * Rejects 3D sources/materials, enabled audio,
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
/* As above, with document-owned H2TM references resolved beneath a trusted
 * project root matching the asset manager's root. Each layer is axis-aligned,
 * capped at 256 chunks; up to 32 layers / 16,384 total occupied cells.
 * Missing/mismatched assets reject the whole projection. Tile items are
 * immutable presentation snapshots, not runtime physics entities.
 * An optional H2TS reference resolves authored terrain rules and static
 * collision boxes. Total collision count is limited by the existing physics
 * obstacle limit. A missing/mismatched tileset rejects the candidate. */
henka_result henka_scene_document2d_create_with_root(const henka_scene_document* document,
    henka_asset_manager* assets,const char* project_root,henka_camera2d_viewport viewport,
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
/* Compose canonical scene sprites first, then document tile cells. NULL/0
 * measures. On LIMIT only required_count changes; scratch may change on
 * other failures. Stable non-overlapping caller buffers required. */
henka_result henka_scene_document2d_collect(const henka_scene_document2d* projection,
    henka_sprite2d_item* items,size_t capacity,size_t* required_count);
size_t henka_scene_document2d_tile_count(const henka_scene_document2d* projection);
/* Borrow the canonical static tile collision snapshot for explicit controller
 * or overlap calls. Cell IDs match the composed sprite snapshot. Hiding a
 * visual layer does not disable collision. Pointer valid until destruction.
 * This does not install the boxes in a physics world or schedule gameplay. */
const henka_physics2d_box* henka_scene_document2d_tile_collision(
    const henka_scene_document2d* projection,size_t* count);
/* Resolve an actual projected tile cell key to its owning persistent object
 * and coordinates. Cell presentation IDs are local to this projection. */
henka_result henka_scene_document2d_tile_cell(const henka_scene_document2d* projection,
    uint64_t cell_key,henka_scene_document_id* object,int32_t* x,int32_t* y);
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
