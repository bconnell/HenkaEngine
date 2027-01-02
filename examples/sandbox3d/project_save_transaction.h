#ifndef SANDBOX3D_PROJECT_SAVE_TRANSACTION_H
#define SANDBOX3D_PROJECT_SAVE_TRANSACTION_H

#include <stdbool.h>

#include <henka/persistence.h>
#include <henka/authoring_mesh.h>
#include <henka/scene_document.h>

#include "project_path.h"

/*
 * Stage both project save authorities before publishing either one. If the
 * manifest commit fails after the scene commit, restore the previous scene
 * file (or remove the newly-created scene file).
 */
henka_result sandbox3d_project_save_transaction(
    const henka_scene_document* candidate_scene,
    const henka_settings* candidate_manifest,
    const char* project_root,
    const char* scene_relative_path,
    const char* manifest_relative_path,
    bool allow_scene_replace);

/* Native source extension of the existing project transaction. Each
 * input is a committed native mesh, keyed by its existing Scene Document ID.
 * Unlisted document sources are preserved. No live ownership is transferred.
 * Stages immutable confined HAMS generations in the inspected scene directory
 * (creating missing confined parents) before committing the scene and manifest. On success returns a newly owned document with exact source paths;
 * the input remains unchanged. On failure the output remains NULL and only
 * unpublished, identity-verified generations are retired. Optional metadata accompanies the committed mesh; rigs and history
 * are not represented by this transaction. */
typedef struct sandbox3d_project_native_geometry
{
    henka_scene_document_id id;
    const henka_authoring_mesh* mesh;
    /* Optional prepared metadata, borrowed for the synchronous transaction. */
    const henka_settings* metadata;
    /* Present only for an explicitly converted ordinary OBJ asset. The
     * coordinator verifies this borrowed prior asset against the persisted
     * source and the replacement live render before transaction admission. */
    const henka_mesh* imported_asset_mesh;
} sandbox3d_project_native_geometry;

/* Explicit prepare/publish lifecycle for the editor's existing reversible
 * document swap. The prepared document remains caller-owned; the stage owns
 * only generated file identities. Publication binds to its original paths
 * and verifies every staged reference before the existing transaction runs.
 * Destroy the stage on every exit; published/possibly referenced files stay. */
typedef struct sandbox3d_project_native_geometry_stage sandbox3d_project_native_geometry_stage;
/* Only ordinary OBJ render sources may become native HAMS through this
 * explicitly supplied committed-mesh transaction. Never sever prefab/glTF
 * instance provenance implicitly. */
bool sandbox3d_project_native_geometry_import_source_supported(
    const henka_scene_document_object* object);
henka_result sandbox3d_project_prepare_native_geometry(
    const henka_scene_document* candidate_scene,
    const char* project_root, const char* scene_relative_path,
    const char* manifest_relative_path,
    const sandbox3d_project_native_geometry* sources, size_t source_count,
    henka_scene_document** out_prepared_scene,
    sandbox3d_project_native_geometry_stage** out_stage);
/* Admit one explicitly staged derived assembly root, never a generic v9
 * bypass. Verify the canonical prepared document against both exact source
 * meshes and root metadata/cache before returning; reverify before publish.
 * Cancel retains no generated files, source operands remain untouched. */
henka_result sandbox3d_project_prepare_assembly_geometry(
    const henka_scene_document* candidate_scene,
    const char* project_root,const char* scene_relative_path,const char* manifest_relative_path,
    const sandbox3d_project_native_geometry* source,
    henka_scene_document** out_prepared_scene,sandbox3d_project_native_geometry_stage** out_stage);
henka_result sandbox3d_project_publish_native_geometry(
    sandbox3d_project_native_geometry_stage* stage,
    const henka_scene_document* prepared_scene,
    const henka_settings* candidate_manifest, bool allow_scene_replace);
/* Shared generation lease across candidate scene and Undo/Redo owners. */
henka_result sandbox3d_project_native_geometry_stage_retain(sandbox3d_project_native_geometry_stage* stage);
henka_scene_document_id sandbox3d_project_native_geometry_stage_assembly_root(
    const sandbox3d_project_native_geometry_stage* stage);
bool sandbox3d_project_native_geometry_stage_is_pending(const sandbox3d_project_native_geometry_stage* stage);
henka_result sandbox3d_project_publish_native_geometry_batch(
    sandbox3d_project_native_geometry_stage* const* stages,size_t count,
    const henka_scene_document* prepared_scene,const henka_settings* manifest,bool allow_scene_replace);
void sandbox3d_project_destroy_native_geometry_stage(
    sandbox3d_project_native_geometry_stage* stage);

henka_result sandbox3d_project_save_native_geometry_transaction(
    const henka_scene_document* candidate_scene,
    const henka_settings* candidate_manifest,
    const char* project_root,
    const char* scene_relative_path,
    const char* manifest_relative_path,
    bool allow_scene_replace,
    const sandbox3d_project_native_geometry* sources,
    size_t source_count,
    henka_scene_document** out_saved_scene);

/* Relocates a saved project file and optionally publishes a replacement
 * manifest. The source is restored if manifest publication fails. */
henka_result sandbox3d_project_move_scene_transaction(
    const char* project_root,
    const char* source_relative_path,
    const char* destination_relative_path,
    const char* manifest_relative_path,
    const henka_settings* candidate_manifest);

/* Copies a saved scene file to a new confined project path. The source and
 * project manifest remain unchanged; the destination is published atomically
 * and is never replaced. */
henka_result sandbox3d_project_duplicate_scene_transaction(
    const char* project_root,
    const char* source_relative_path,
    const char* destination_relative_path);

/* Deletes exactly one existing regular scene file under the project root.
 * Callers must establish that the scene is not active or a startup target. */
henka_result sandbox3d_project_delete_scene_transaction(
    const char* project_root,
    const char* scene_relative_path,
    const sandbox3d_project_file_identity* expected_identity);

#endif
