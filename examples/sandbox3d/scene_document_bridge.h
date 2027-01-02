#ifndef SANDBOX3D_SCENE_DOCUMENT_BRIDGE_H
#define SANDBOX3D_SCENE_DOCUMENT_BRIDGE_H

#include <stddef.h>

#include <henka/physics.h>
#include <henka/physics2d_world.h>
#include <henka/assets.h>
#include <henka/scene_document.h>

typedef struct sandbox3d_scene_document_bridge sandbox3d_scene_document_bridge;
typedef struct sandbox3d_assembly_projection sandbox3d_assembly_projection;

/* The bridge borrows the document, scene, and physics world. It owns only a
 * bounded persistent-ID to generation-checked-runtime-handle mapping. */
henka_result sandbox3d_scene_document_bridge_create(
    henka_scene_document* document,
    henka_scene* scene,
    sandbox3d_scene_document_bridge** out_bridge);
/* Attaches the borrowed project asset authority used to reconstruct persisted
 * manager-owned texture overrides. The bridge does not retain or destroy it. */
henka_result sandbox3d_scene_document_bridge_set_asset_manager(
    sandbox3d_scene_document_bridge* bridge,
    henka_asset_manager* assets);
/* Also retains the trusted stable project root by value. */
henka_result sandbox3d_scene_document_bridge_set_project_assets(
    sandbox3d_scene_document_bridge* bridge, henka_asset_manager* assets,
    const char* project_root);
/* Borrow an already whole-document-validated active projection. Authored
 * object records remain untouched; only runtime presentation/body view is
 * suppressed for source operands. The projection owner outlives the bridge. */
henka_result sandbox3d_scene_document_bridge_set_assembly_projection(
    sandbox3d_scene_document_bridge* bridge,const sandbox3d_assembly_projection* projection);
henka_result sandbox3d_scene_document_bridge_get_runtime_object(
    const sandbox3d_scene_document_bridge* bridge,henka_scene_document_id id,
    henka_scene_document_object* out_object);
void sandbox3d_scene_document_bridge_destroy(
    sandbox3d_scene_document_bridge* bridge);
size_t sandbox3d_scene_document_bridge_get_binding_count(
    const sandbox3d_scene_document_bridge* bridge);
henka_result sandbox3d_scene_document_bridge_get_binding_at(
    const sandbox3d_scene_document_bridge* bridge,
    size_t index,
    henka_scene_document_id* out_document_id,
    henka_entity* out_entity);
/* Validation requires a one-to-one set of persistent document IDs and live
 * runtime bindings; names and array positions are not identity. */
henka_result sandbox3d_scene_document_bridge_validate(
    const sandbox3d_scene_document_bridge* bridge);
henka_result sandbox3d_scene_document_bridge_begin_play(
    sandbox3d_scene_document_bridge* bridge);
henka_result sandbox3d_scene_document_bridge_end_play(
    sandbox3d_scene_document_bridge* bridge);
bool sandbox3d_scene_document_bridge_is_play_locked(
    const sandbox3d_scene_document_bridge* bridge);
henka_scene* sandbox3d_scene_document_bridge_get_scene(
    const sandbox3d_scene_document_bridge* bridge);
const henka_scene_document* sandbox3d_scene_document_bridge_get_document(
    const sandbox3d_scene_document_bridge* bridge);
henka_result sandbox3d_scene_document_bridge_get_object(
    const sandbox3d_scene_document_bridge* bridge,
    henka_scene_document_id document_id,
    henka_scene_document_object* out_object);

/* Overlays the pointer-free authored renderer fields on a borrowed runtime
 * material. Texture, shader, and terrain dependency pointers remain owned by
 * the supplied material so manager-backed instances can be reconstructed by
 * identity without copying asset authority into the document. */
henka_result sandbox3d_scene_document_bridge_overlay_material(
    const henka_scene_document_renderer* renderer,
    henka_material* in_out_material);
/* Compare all pointer-free material presentation fields shared by capture and
 * application; dependency identities are checked separately by callers. */
bool sandbox3d_scene_document_bridge_material_scalars_equal(
    const henka_material* left,const henka_material* right);
/* Candidate-first resolution; preserve input material on failure. */
henka_result sandbox3d_scene_document_bridge_apply_project_texture_overrides(
    henka_asset_manager* assets, const char* root,
    const henka_scene_document_renderer* renderer, henka_material* in_out_material);
henka_result sandbox3d_scene_document_bridge_apply_texture_overrides(
    henka_asset_manager* assets, const henka_scene_document_renderer* renderer,
    henka_material* in_out_material);

/* Preflight binding storage before changing document identities. */
henka_result sandbox3d_scene_document_bridge_reserve_bindings(
    sandbox3d_scene_document_bridge* bridge,size_t capacity);
henka_result sandbox3d_scene_document_bridge_bind(
    sandbox3d_scene_document_bridge* bridge,
    henka_scene_document_id document_id,
    henka_entity entity);
henka_result sandbox3d_scene_document_bridge_unbind(
    sandbox3d_scene_document_bridge* bridge,
    henka_scene_document_id document_id);
henka_result sandbox3d_scene_document_bridge_get_entity(
    const sandbox3d_scene_document_bridge* bridge,
    henka_scene_document_id document_id,
    henka_entity* out_entity);

/* Applies validated authoring presentation values to the already-bound
 * runtime entity. Runtime resources and physics bodies remain external. */
henka_result sandbox3d_scene_document_bridge_apply_object(
    const sandbox3d_scene_document_bridge* bridge,
    henka_scene_document_id document_id);
/* Applies all bound object presentations after staging every fallible scene
 * allocation. A failure leaves the live scene unchanged. */
henka_result sandbox3d_scene_document_bridge_apply_objects(
    const sandbox3d_scene_document_bridge* bridge);
/* Applies one supplied object value to a candidate scene. The candidate must
 * be discarded unless all related authoring operations also succeed; this
 * helper does not mutate the borrowed Scene Document. */
henka_result sandbox3d_scene_document_bridge_apply_object_candidate(
    const sandbox3d_scene_document_bridge* bridge,
    henka_scene_document_id document_id,
    const henka_scene_document_object* object);

/* Applies all persisted parent links to bound runtime entities in parent-first
 * order while preserving each entity's authored world transform. The bridge
 * rejects bound children whose document parent is not bound and restores the
 * prior runtime parent links if a runtime parenting operation fails. */
henka_result sandbox3d_scene_document_bridge_apply_hierarchy(
    const sandbox3d_scene_document_bridge* bridge);
/* Applies hierarchy using one supplied candidate object in place of the
 * persisted document value. The borrowed Scene Document is not changed. */
henka_result sandbox3d_scene_document_bridge_apply_hierarchy_candidate(
    const sandbox3d_scene_document_bridge* bridge,
    henka_scene_document_id document_id,
    const henka_scene_document_object* object);

/* Applies an optional authored scene camera. Legacy documents without a
 * camera leave the current runtime camera unchanged. */
henka_result sandbox3d_scene_document_bridge_apply_camera(
    const sandbox3d_scene_document_bridge* bridge);

/* Copies the current runtime camera into the authored document for saving. */
henka_result sandbox3d_scene_document_bridge_sync_camera(
    sandbox3d_scene_document_bridge* bridge);

/* Copies runtime-owned presentation and hierarchy values back into a
 * candidate object and commits them through the Scene Document validation
 * boundary. A non-root runtime parent must be another bound document entity;
 * otherwise the sync fails closed. */
henka_result sandbox3d_scene_document_bridge_sync_object(
    sandbox3d_scene_document_bridge* bridge,
    henka_scene_document_id document_id);

/* Converts the pure authored physics component into the existing runtime
 * body descriptor without serializing runtime body IDs or pointers. */
henka_result sandbox3d_scene_document_bridge_make_physics_body_desc(
    const sandbox3d_scene_document_bridge* bridge,
    henka_scene_document_id document_id,
    henka_physics_body_desc* out_desc);
/* Builds a static collider from the same confined native source as the
 * scene's unmodified geometry. Physics owns verified array copies after
 * publication; no borrowed mesh data escapes. */
henka_result sandbox3d_scene_document_bridge_create_native_mesh_body(
    const sandbox3d_scene_document_bridge* bridge,
    henka_scene_document_id document_id,
    henka_physics_world* world,
    henka_physics_body_id* out_body);


/* Explicit runtime attachment using persistent document object IDs as
 * physics body IDs. No implicit creation or mutation of authored objects.
 * The caller owns the resulting exclusive scene link and must release it
 * before replacing bindings or beginning a competing physics session.
 * The bridge rejects bind/unbind and conventional Play while the scene
 * has an active exclusive 2D physics owner.
 * Checkpoints are project-local to the matching document, not portable
 * across unrelated documents that happen to reuse numeric IDs. */
henka_result sandbox3d_scene_document_bridge_create_physics2d_link(
    const sandbox3d_scene_document_bridge* bridge,const henka_world2d* world,
    const henka_world2d_config* config,henka_world2d_scene_link** out_link);

#endif
